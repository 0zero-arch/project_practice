#!/usr/bin/env python3
"""Deploy EnvMon to the Ubuntu server.

Secrets come from %USERPROFILE%\\.ssh\\envmon_*.json and never touch the repo.
"""

import json
import os
import shlex
import sys
import time
from pathlib import Path

import paramiko

ROOT = Path(__file__).resolve().parent.parent
SERVER_DIR = ROOT / "server"
HOME = Path(os.path.expanduser("~"))

CRED_PATH = HOME / ".ssh" / "envmon_server.json"
SMTP_PATH = HOME / ".ssh" / "envmon_smtp.json"
DEV_PATH = HOME / ".ssh" / "envmon_device.json"
ENV_PATH = HOME / ".ssh" / "envmon.env"

STAGE = "/home/ubuntu/envmon_upload"


def load_json(p: Path) -> dict:
    with open(p, "r", encoding="utf-8") as f:
        return json.load(f)


creds = load_json(CRED_PATH)
smtp = load_json(SMTP_PATH)
dev = load_json(DEV_PATH)
TOKEN = dev["device_token"]

client = paramiko.SSHClient()
client.set_missing_host_key_policy(paramiko.AutoAddPolicy())
client.connect(
    creds["host"],
    port=int(creds.get("port", 22)),
    username=creds["user"],
    password=creds["password"],
    timeout=20,
    banner_timeout=20,
    auth_timeout=20,
)
sftp = client.open_sftp()


def run(cmd: str, sudo: bool = False, timeout: int = 600, check: bool = True,
        quiet: bool = False, label: str = "") -> tuple[int, str, str]:
    full = ("sudo -S -p '' " if sudo else "") + "bash -lc " + shlex.quote(cmd)
    stdin, stdout, stderr = client.exec_command(full, timeout=timeout)
    if sudo:
        stdin.write(creds["password"] + "\n")
        stdin.flush()
        stdin.channel.shutdown_write()
    out = stdout.read().decode("utf-8", "replace")
    err = stderr.read().decode("utf-8", "replace")
    code = stdout.channel.recv_exit_status()
    if not quiet:
        if out.strip():
            print(out.rstrip())
        if err.strip():
            print("  stderr:", err.rstrip()[:500])
    if check and code != 0:
        raise RuntimeError(f"command failed ({code}) {label or cmd[:60]}")
    return code, out, err


def upload(rel: str) -> None:
    local = SERVER_DIR / rel
    remote = f"{STAGE}/{rel}"
    sftp.put(str(local), remote)
    print(f"  uploaded {rel}")


def main() -> int:
    print("== staging files")
    run(f"mkdir -p {STAGE}/static", label="mkdir stage")
    for rel in [
        "app.py",
        "requirements.txt",
        "envmon.service",
        "nginx_envmon.conf",
        "static/index.html",
        "static/echarts.min.js",
    ]:
        upload(rel)

    env_text = (
        f"ENVMON_DEVICE_TOKEN={TOKEN}\n"
        f"ENVMON_SMTP_HOST={smtp['host']}\n"
        f"ENVMON_SMTP_PORT={smtp.get('port', 465)}\n"
        f"ENVMON_SMTP_USER={smtp['user']}\n"
        f"ENVMON_SMTP_PASS={smtp['password']}\n"
        f"ENVMON_ALERT_TO={smtp.get('to', smtp['user'])}\n"
        f"ENVMON_ALERT_COOLDOWN=600\n"
    )
    ENV_PATH.write_text(env_text, encoding="utf-8")
    sftp.put(str(ENV_PATH), f"{STAGE}/envmon.env")
    print("  uploaded envmon.env")

    print("== user and directories")
    run("id -u envmon >/dev/null 2>&1 || useradd -r -d /opt/envmon -s /usr/sbin/nologin envmon",
        sudo=True, label="create user")
    run("mkdir -p /opt/envmon/data /opt/envmon/static", sudo=True, label="mkdir /opt")

    print("== install files")
    run(f"cp -f {STAGE}/app.py {STAGE}/requirements.txt /opt/envmon/", sudo=True)
    run(f"cp -f {STAGE}/static/index.html {STAGE}/static/echarts.min.js /opt/envmon/static/",
        sudo=True)
    run(f"cp -f {STAGE}/envmon.env /opt/envmon/.env", sudo=True)
    run("chown -R envmon:envmon /opt/envmon && chmod 600 /opt/envmon/.env", sudo=True)

    print("== pip install (target dir, no venv)")
    run("mkdir -p /opt/envmon/lib && chown envmon:envmon /opt/envmon/lib", sudo=True)
    run("sudo -u envmon python3 -m pip install --no-cache-dir "
        "--target /opt/envmon/lib "
        "-i https://pypi.tuna.tsinghua.edu.cn/simple -r /opt/envmon/requirements.txt",
        sudo=True, timeout=900, label="pip")

    print("== systemd")
    run(f"cp -f {STAGE}/envmon.service /etc/systemd/system/envmon.service", sudo=True)
    run("systemctl daemon-reload && systemctl enable --now envmon", sudo=True, label="systemd")
    time.sleep(2)
    run("systemctl --no-pager --lines=5 status envmon", sudo=True, check=False)

    print("== nginx")
    run("cp -a /etc/nginx/sites-available/study-planning-assistant "
        "/etc/nginx/sites-available/study-planning-assistant.bak.envmon.$(date +%s)",
        sudo=True, label="nginx backup")
    run(f"cp -f {STAGE}/nginx_envmon.conf /etc/nginx/sites-available/study-planning-assistant",
        sudo=True)
    code, _, _ = run("nginx -t", sudo=True, check=False, quiet=True)
    if code != 0:
        print("  nginx config invalid, restoring backup")
        run("cp -f $(ls -t /etc/nginx/sites-available/study-planning-assistant.bak.envmon.* | head -1) "
            "/etc/nginx/sites-available/study-planning-assistant", sudo=True)
        run("systemctl reload nginx", sudo=True, check=False)
        return 1
    run("systemctl reload nginx", sudo=True, label="nginx reload")

    print("== health")
    run("curl -s --max-time 5 http://127.0.0.1:8090/api/v1/health", sudo=True, check=False)
    run("curl -s --max-time 5 http://127.0.0.1/envmon/api/v1/health", sudo=True, check=False)

    print("== smoke test")
    payload = json.dumps({"device_id": "test-01", "t": 25.0, "h": 50.0, "state": 0})
    run(
        "curl -s --max-time 5 -X POST http://127.0.0.1:8090/api/v1/readings "
        "-H 'Content-Type: application/json' "
        f"-H {shlex.quote('X-Device-Token: ' + TOKEN)} "
        f"-d {shlex.quote(payload)}",
        sudo=True, check=False, label="post reading",
    )
    run("curl -s --max-time 5 'http://127.0.0.1:8090/api/v1/stats?hours=1&device=test-01'",
        sudo=True, check=False)

    print("== alarm email test")
    payload2 = json.dumps({"device_id": "test-01", "t": 33.0, "h": 85.0, "state": 2})
    run(
        "curl -s --max-time 5 -X POST http://127.0.0.1:8090/api/v1/readings "
        "-H 'Content-Type: application/json' "
        f"-H {shlex.quote('X-Device-Token: ' + TOKEN)} "
        f"-d {shlex.quote(payload2)}",
        sudo=True, check=False, label="post alarm",
    )
    time.sleep(4)
    run("curl -s --max-time 5 'http://127.0.0.1:8090/api/v1/alerts?device=test-01'",
        sudo=True, check=False)
    run("journalctl -u envmon --no-pager --lines=15", sudo=True, check=False)

    print()
    print(f"DONE: http://{creds['host']}/envmon/")
    sftp.close()
    client.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())