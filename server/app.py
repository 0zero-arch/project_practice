"""EnvMon API + dashboard.

FastAPI + SQLite. Device posts readings with X-Device-Token.
Sends an email when a device transitions into ALARM (with cooldown).
"""

import csv
import io
import os
import smtplib
import sqlite3
import threading
import time
from contextlib import closing
from email.message import EmailMessage
from pathlib import Path
from typing import Optional

from fastapi import FastAPI, Header, HTTPException, Query
from fastapi.responses import FileResponse, StreamingResponse
from pydantic import BaseModel, Field

BASE = Path(__file__).resolve().parent
DB_PATH = Path(os.getenv("ENVMON_DB", str(BASE / "data" / "envmon.db")))
STATIC = BASE / "static"

DEVICE_TOKEN = os.getenv("ENVMON_DEVICE_TOKEN", "")
SMTP_HOST = os.getenv("ENVMON_SMTP_HOST", "smtp.qq.com")
SMTP_PORT = int(os.getenv("ENVMON_SMTP_PORT", "465"))
SMTP_USER = os.getenv("ENVMON_SMTP_USER", "")
SMTP_PASS = os.getenv("ENVMON_SMTP_PASS", "")
ALERT_TO = os.getenv("ENVMON_ALERT_TO", SMTP_USER)
ALERT_COOLDOWN = int(os.getenv("ENVMON_ALERT_COOLDOWN", "600"))

app = FastAPI(title="EnvMon", version="1.0")


# ----------------------------- database -----------------------------

def db() -> sqlite3.Connection:
    conn = sqlite3.connect(DB_PATH, timeout=10)
    conn.row_factory = sqlite3.Row
    return conn


def init_db() -> None:
    DB_PATH.parent.mkdir(parents=True, exist_ok=True)
    with closing(db()) as c:
        c.executescript(
            """
            PRAGMA journal_mode=WAL;
            PRAGMA synchronous=NORMAL;

            CREATE TABLE IF NOT EXISTS device (
              id          TEXT PRIMARY KEY,
              name        TEXT,
              last_seen   INTEGER,
              fw_version  TEXT
            );

            CREATE TABLE IF NOT EXISTS reading (
              id          INTEGER PRIMARY KEY AUTOINCREMENT,
              device_id   TEXT NOT NULL,
              ts          INTEGER NOT NULL,
              temp_c      REAL,
              hum_pct     REAL,
              light_raw   INTEGER,
              state       INTEGER,
              UNIQUE (device_id, ts)
            );
            CREATE INDEX IF NOT EXISTS idx_reading_device_ts
              ON reading (device_id, ts);

            CREATE TABLE IF NOT EXISTS alert (
              id          INTEGER PRIMARY KEY AUTOINCREMENT,
              device_id   TEXT NOT NULL,
              ts          INTEGER NOT NULL,
              level       INTEGER NOT NULL,
              metric      TEXT,
              value       REAL,
              notified    INTEGER DEFAULT 0,
              acked       INTEGER DEFAULT 0
            );
            """
        )
        c.commit()


init_db()


def has_token(token: Optional[str]) -> bool:
    return bool(DEVICE_TOKEN) and token == DEVICE_TOKEN


# ----------------------------- models -----------------------------

class ReadingIn(BaseModel):
    device_id: str = Field(default="uno-01", max_length=64)
    ts: Optional[int] = None
    t: float = Field(ge=-40, le=80)
    h: float = Field(ge=0, le=100)
    state: int = Field(default=0, ge=0, le=2)
    light: Optional[int] = Field(default=None, ge=-1, le=1023)


# ----------------------------- email -----------------------------

def send_email(subject: str, body: str) -> bool:
    if not (SMTP_USER and SMTP_PASS and ALERT_TO):
        return False
    msg = EmailMessage()
    msg["Subject"] = subject
    msg["From"] = SMTP_USER
    msg["To"] = ALERT_TO
    msg.set_content(body)
    try:
        with smtplib.SMTP_SSL(SMTP_HOST, SMTP_PORT, timeout=20) as s:
            s.login(SMTP_USER, SMTP_PASS)
            s.send_message(msg)
        return True
    except Exception as exc:  # noqa: BLE001 - log and keep serving
        print(f"[email] failed: {exc}", flush=True)
        return False


def notify_async(alert_id: int, device_id: str, ts: int, metric: str, value: float) -> None:
    def run() -> None:
        when = time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(ts))
        subject = f"[环境监测] {device_id} 进入 ALARM"
        body = (
            f"设备：{device_id}\n"
            f"时间：{when}\n"
            f"触发项：{metric}\n"
            f"数值：{value:.1f}\n"
            f"状态：ALARM（2）\n"
        )
        ok = send_email(subject, body)
        if ok:
            with closing(db()) as c:
                c.execute("UPDATE alert SET notified=1 WHERE id=?", (alert_id,))
                c.commit()

    threading.Thread(target=run, daemon=True).start()


# ----------------------------- API -----------------------------

@app.get("/api/v1/health")
def health():
    return {"ok": True, "time": int(time.time())}


@app.post("/api/v1/readings")
def post_reading(r: ReadingIn, x_device_token: Optional[str] = Header(default=None)):
    if not has_token(x_device_token):
        raise HTTPException(status_code=401, detail="bad device token")

    ts = r.ts if r.ts else int(time.time())
    if ts > 4102444800 or ts < 946684800:  # outside 2000..2100 -> fallback
        ts = int(time.time())

    with closing(db()) as c:
        prev = c.execute(
            "SELECT state FROM reading WHERE device_id=? ORDER BY ts DESC LIMIT 1",
            (r.device_id,),
        ).fetchone()

        cur = c.execute(
            "INSERT OR IGNORE INTO reading (device_id, ts, temp_c, hum_pct, light_raw, state)"
            " VALUES (?,?,?,?,?,?)",
            (r.device_id, ts, r.t, r.h, r.light, r.state),
        )
        if cur.rowcount == 0:
            return {"ok": True, "duplicate": True}

        c.execute(
            "INSERT INTO device (id, name, last_seen) VALUES (?,?,?)"
            " ON CONFLICT(id) DO UPDATE SET last_seen=excluded.last_seen",
            (r.device_id, r.device_id, ts),
        )

        alert = None
        if r.state == 2 and (prev is None or prev["state"] != 2):
            metric, value = "state", 2.0
            if r.h >= 80:
                metric, value = "humidity", r.h
            elif r.t >= 32:
                metric, value = "temperature", r.t
            last = c.execute(
                "SELECT ts FROM alert WHERE device_id=? ORDER BY ts DESC LIMIT 1",
                (r.device_id,),
            ).fetchone()
            if last is None or ts - last["ts"] >= ALERT_COOLDOWN:
                cur2 = c.execute(
                    "INSERT INTO alert (device_id, ts, level, metric, value) VALUES (?,?,?,?,?)",
                    (r.device_id, ts, r.state, metric, value),
                )
                alert = (cur2.lastrowid, r.device_id, ts, metric, value)
        c.commit()

    if alert:
        notify_async(*alert)
    return {"ok": True}


@app.get("/api/v1/readings")
def get_readings(hours: int = Query(default=24, ge=1, le=24 * 30), device: str = "uno-01"):
    since = int(time.time()) - hours * 3600
    with closing(db()) as c:
        rows = c.execute(
            "SELECT ts, temp_c, hum_pct, light_raw, state FROM reading"
            " WHERE device_id=? AND ts>=? ORDER BY ts",
            (device, since),
        ).fetchall()
    return {
        "device": device,
        "points": [
            {
                "ts": r["ts"],
                "t": r["temp_c"],
                "h": r["hum_pct"],
                "light": r["light_raw"],
                "state": r["state"],
            }
            for r in rows
        ],
    }


@app.get("/api/v1/stats")
def get_stats(hours: int = Query(default=24, ge=1, le=24 * 30), device: str = "uno-01"):
    since = int(time.time()) - hours * 3600
    with closing(db()) as c:
        row = c.execute(
            "SELECT COUNT(*) n, AVG(temp_c) t_avg, MIN(temp_c) t_min, MAX(temp_c) t_max,"
            " AVG(hum_pct) h_avg, MIN(hum_pct) h_min, MAX(hum_pct) h_max,"
            " SUM(CASE WHEN state=2 THEN 1 ELSE 0 END) alarms,"
            " SUM(CASE WHEN state=1 THEN 1 ELSE 0 END) warns"
            " FROM reading WHERE device_id=? AND ts>=?",
            (device, since),
        ).fetchone()
        dev = c.execute("SELECT last_seen FROM device WHERE id=?", (device,)).fetchone()

    n = row["n"] or 0
    expected = max(1, hours * 1800)  # one sample per 2 s
    last_seen = dev["last_seen"] if dev else None
    return {
        "device": device,
        "hours": hours,
        "count": n,
        "completeness": round(min(100.0, n / expected * 100.0), 2),
        "temp": {
            "avg": None if row["t_avg"] is None else round(row["t_avg"], 2),
            "min": row["t_min"],
            "max": row["t_max"],
        },
        "hum": {
            "avg": None if row["h_avg"] is None else round(row["h_avg"], 2),
            "min": row["h_min"],
            "max": row["h_max"],
        },
        "alarm_count": row["alarms"] or 0,
        "warn_count": row["warns"] or 0,
        "last_seen": last_seen,
        "online": bool(last_seen and time.time() - last_seen < 30),
    }


@app.get("/api/v1/alerts")
def get_alerts(limit: int = Query(default=50, ge=1, le=500), device: str = "uno-01"):
    with closing(db()) as c:
        rows = c.execute(
            "SELECT id, ts, level, metric, value, notified, acked FROM alert"
            " WHERE device_id=? ORDER BY ts DESC LIMIT ?",
            (device, limit),
        ).fetchall()
    return {"alerts": [dict(r) for r in rows]}


@app.get("/api/v1/devices")
def get_devices():
    with closing(db()) as c:
        rows = c.execute("SELECT id, name, last_seen FROM device ORDER BY last_seen DESC").fetchall()
    now = time.time()
    return {
        "devices": [
            {**dict(r), "online": bool(r["last_seen"] and now - r["last_seen"] < 30)}
            for r in rows
        ]
    }


@app.get("/api/v1/export.csv")
def export_csv(hours: int = Query(default=24, ge=1, le=24 * 30), device: str = "uno-01"):
    since = int(time.time()) - hours * 3600
    with closing(db()) as c:
        rows = c.execute(
            "SELECT ts, temp_c, hum_pct, light_raw, state FROM reading"
            " WHERE device_id=? AND ts>=? ORDER BY ts",
            (device, since),
        ).fetchall()

    buf = io.StringIO()
    w = csv.writer(buf)
    w.writerow(["ts", "iso_time", "temp_c", "hum_pct", "light_raw", "state"])
    for r in rows:
        w.writerow(
            [
                r["ts"],
                time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(r["ts"])),
                r["temp_c"],
                r["hum_pct"],
                r["light_raw"],
                r["state"],
            ]
        )
    buf.seek(0)
    return StreamingResponse(
        iter([buf.getvalue()]),
        media_type="text/csv",
        headers={"Content-Disposition": "attachment; filename=envmon.csv"},
    )


# ----------------------------- static -----------------------------

@app.get("/")
def index():
    return FileResponse(STATIC / "index.html")


@app.get("/static/{path:path}")
def static_file(path: str):
    f = (STATIC / path).resolve()
    if not str(f).startswith(str(STATIC.resolve())) or not f.is_file():
        raise HTTPException(status_code=404)
    return FileResponse(f)