/*
 * EnvMon ESP32 gateway
 *
 * Uno -> ESP32 (UART2, 9600):  {"ms":1234,"t":25.8,"h":49.0,"s":0}
 * ESP32 -> server (HTTP POST): readings API with X-Device-Token
 *
 * Features:
 *   - NTP time sync (Asia/Shanghai)
 *   - Offline buffer in LittleFS, replayed when WiFi returns
 *   - Simple status LED on GPIO2
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <time.h>
#include <vector>

#include "secrets.h"

HardwareSerial UnoSerial(2);
const int PIN_RX2 = 16;
const int PIN_TX2 = 17;
const int PIN_LED = 2;

const char *BUFFER_FILE = "/pending.ndjson";
const char *TEMP_FILE = "/pending.tmp";
const size_t MAX_BUFFER_LINES = 2000;
const int FLUSH_BATCH = 20;

bool wifiAttempting = false;
unsigned long wifiAttemptStart = 0;
unsigned long lastFlush = 0;
unsigned long lastBlink = 0;
bool ledOn = false;

bool timeSynced = false;
bool ntpStarted = false;
unsigned long ntpStartMs = 0;

bool ensureWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    wifiAttempting = false;
    return true;
  }

  // Start one association and give it time; restarting every few seconds
  // aborts the attempt before the AP can complete the handshake.
  if (!wifiAttempting) {
    Serial.printf("[wifi] connecting... (status=%d)\n", (int)WiFi.status());
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    wifiAttempting = true;
    wifiAttemptStart = millis();
    return false;
  }

  if (millis() - wifiAttemptStart > 30000) {
    Serial.printf("[wifi] retry (status=%d)\n", (int)WiFi.status());
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    wifiAttemptStart = millis();
  }
  return false;
}

void startNtp() {
  configTime(8 * 3600, 0, "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
  ntpStarted = true;
  ntpStartMs = millis();
  Serial.println("[ntp] sync started");
}

// Give rows buffered before the clock was valid an absolute timestamp.
// They were stored back-to-back at 1 Hz, so back-fill from "now" keeps order.
void stampBuffered() {
  File f = LittleFS.open(BUFFER_FILE, "r");
  if (!f) return;

  size_t need = 0;
  long minTs = 0;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    l.trim();
    if (!l.length()) continue;
    JsonDocument d;
    if (deserializeJson(d, l)) continue;
    if (d["ts"].isNull()) {
      need++;
    } else {
      long v = d["ts"].as<long>();
      if (minTs == 0 || v < minTs) minTs = v;
    }
  }
  f.close();
  if (!need) return;

  File in = LittleFS.open(BUFFER_FILE, "r");
  File out = LittleFS.open(TEMP_FILE, "w");
  if (!in || !out) return;

  long end = (long)time(nullptr);
  if (minTs > 0 && minTs - 1 < end) end = minTs - 1;
  long ts = end - (long)need;
  while (in.available()) {
    String l = in.readStringUntil('\n');
    l.trim();
    if (!l.length()) continue;
    JsonDocument d;
    if (deserializeJson(d, l)) {
      out.println(l);
      continue;
    }
    if (d["ts"].isNull()) {
      ts++;
      d["ts"] = ts;
    }
    String p;
    serializeJson(d, p);
    out.println(p);
  }
  in.close();
  out.close();
  LittleFS.remove(BUFFER_FILE);
  LittleFS.rename(TEMP_FILE, BUFFER_FILE);
  Serial.printf("[buffer] stamped %u rows\n", (unsigned)need);
}

// Non-blocking: poll the clock; never stalls the Uno UART while waiting.
void updateTime() {
  time_t now = time(nullptr);
  if (now > 1700000000) {
    if (!timeSynced) {
      timeSynced = true;
      Serial.printf("[ntp] epoch=%ld\n", (long)now);
      stampBuffered();
    }
    return;
  }

  if (WiFi.status() != WL_CONNECTED) return;
  if (!ntpStarted) {
    startNtp();
    return;
  }

  if (millis() - ntpStartMs > 60000) {
    Serial.println("[ntp] retry");
    startNtp();
  }
}

bool postJson(const String &payload) {
  if (WiFi.status() != WL_CONNECTED) return false;

  HTTPClient http;
  http.setTimeout(5000);
  http.setReuse(true);
  if (!http.begin(API_URL)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Device-Token", DEVICE_TOKEN);
  int code = http.POST(payload);
  http.end();

  if (code != 200) {
    Serial.printf("[post] HTTP %d\n", code);
    return false;
  }
  return true;
}

void trimBuffer() {
  File f = LittleFS.open(BUFFER_FILE, "r");
  if (!f) return;
  size_t bytes = f.size();
  f.close();
  if (bytes < MAX_BUFFER_LINES * 64) return;

  File in = LittleFS.open(BUFFER_FILE, "r");
  std::vector<String> lines;
  while (in.available()) {
    String l = in.readStringUntil('\n');
    l.trim();
    if (l.length()) lines.push_back(l);
  }
  in.close();

  size_t keep = MAX_BUFFER_LINES / 2;
  size_t start = lines.size() > keep ? lines.size() - keep : 0;

  File out = LittleFS.open(TEMP_FILE, "w");
  for (size_t i = start; i < lines.size(); i++) out.println(lines[i]);
  out.close();

  LittleFS.remove(BUFFER_FILE);
  LittleFS.rename(TEMP_FILE, BUFFER_FILE);
  Serial.printf("[buffer] trimmed to %u lines\n", (unsigned)(lines.size() - start));
}

void appendLine(const String &line) {
  File f = LittleFS.open(BUFFER_FILE, "a");
  if (!f) {
    Serial.println("[buffer] open failed");
    return;
  }
  f.println(line);
  f.close();
  trimBuffer();
}

void flushBuffer() {
  File f = LittleFS.open(BUFFER_FILE, "r");
  if (!f) return;

  File t = LittleFS.open(TEMP_FILE, "w");
  int sent = 0, total = 0;
  bool stop = false;

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (!line.length()) continue;
    total++;

    if (!stop && sent < FLUSH_BATCH && postJson(line)) {
      sent++;
      continue;
    }
    stop = true;
    t.println(line);
  }

  f.close();
  t.close();
  LittleFS.remove(BUFFER_FILE);
  if (total > sent) {
    LittleFS.rename(TEMP_FILE, BUFFER_FILE);
  } else {
    LittleFS.remove(TEMP_FILE);
  }
  if (sent) Serial.printf("[flush] sent=%d kept=%d\n", sent, total - sent);
}

void handleUnoLine(const String &line) {
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, line);
  if (err) {
    Serial.printf("[uno] bad json: %s\n", line.c_str());
    return;
  }

  float t = doc["t"].as<float>();
  float h = doc["h"].as<float>();
  int s = doc["s"] | 0;
  if (isnan(t) || isnan(h)) return;

  time_t now = time(nullptr);
  bool haveTime = timeSynced && now > 1700000000;

  JsonDocument out;
  out["device_id"] = DEVICE_ID;
  out["t"] = t;
  out["h"] = h;
  out["state"] = s;
  if (haveTime) out["ts"] = (long)now;

  String payload;
  serializeJson(out, payload);

  if (haveTime && postJson(payload)) return;
  appendLine(payload);
  Serial.println("[buffer] stored, offline");
}

void updateLed() {
  bool connected = (WiFi.status() == WL_CONNECTED);
  if (connected) {
    digitalWrite(PIN_LED, HIGH);
    return;
  }
  if (millis() - lastBlink > 500) {
    lastBlink = millis();
    ledOn = !ledOn;
    digitalWrite(PIN_LED, ledOn ? HIGH : LOW);
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  UnoSerial.begin(9600, SERIAL_8N1, PIN_RX2, PIN_TX2);

  if (!LittleFS.begin(true)) {
    Serial.println("[fs] LittleFS mount failed");
  }

  WiFi.mode(WIFI_STA);
  Serial.println("[boot] envmon gateway");
  ensureWiFi();
  Serial.println("[boot] ready");
}

void loop() {
  ensureWiFi();
  updateTime();
  updateLed();

  static String line;
  while (UnoSerial.available()) {
    char c = (char)UnoSerial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (line.length()) handleUnoLine(line);
      line = "";
    } else if (line.length() < 256) {
      line += c;
    }
  }

  if (WiFi.status() == WL_CONNECTED && timeSynced && millis() - lastFlush > 5000) {
    lastFlush = millis();
    flushBuffer();
  }

  delay(2);
}