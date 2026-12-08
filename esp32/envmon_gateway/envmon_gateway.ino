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

unsigned long lastWifiTry = 0;
unsigned long lastFlush = 0;
unsigned long lastBlink = 0;
bool ledOn = false;

bool ensureWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (millis() - lastWifiTry < 10000) return false;
  lastWifiTry = millis();
  Serial.println("[wifi] connecting...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  return false;
}

void syncTime() {
  configTime(8 * 3600, 0, "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
  time_t now = time(nullptr);
  int tries = 0;
  while (now < 1700000000 && tries < 20) {
    delay(500);
    now = time(nullptr);
    tries++;
  }
  Serial.printf("[ntp] epoch=%ld\n", (long)now);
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
  JsonDocument out;
  out["device_id"] = DEVICE_ID;
  if (now > 1700000000) out["ts"] = (long)now;
  out["t"] = t;
  out["h"] = h;
  out["state"] = s;

  String payload;
  serializeJson(out, payload);

  if (!postJson(payload)) {
    appendLine(payload);
    Serial.println("[buffer] stored, offline");
  }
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
  syncTime();
  Serial.println("[boot] ready");
}

void loop() {
  ensureWiFi();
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

  if (WiFi.status() == WL_CONNECTED && millis() - lastFlush > 5000) {
    lastFlush = millis();
    flushBuffer();
  }

  delay(2);
}