/*
 * WiFi 学习 03：NTP 对时 + HTTP GET
 *
 * 使用前：复制 secrets.h.example 为 secrets.h 并填写 WiFi。
 *
 * 预期输出：
 *   [ntp] 2026-12-04 20:15:03
 *   [http] GET http://101.35.163.174/envmon/api/v1/health
 *   [http] code=200 body={"ok":true,"time":...}
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <time.h>
#include "secrets.h"

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("connecting to \"%s\"", WIFI_SSID);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("connected, IP=%s RSSI=%d\n",
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else {
    Serial.println("WiFi connect failed, will retry in loop");
  }
}

void syncTime() {
  configTime(8 * 3600, 0, "ntp.aliyun.com", "cn.pool.ntp.org", "pool.ntp.org");
  Serial.println("syncing NTP...");
  time_t now = time(nullptr);
  int tries = 0;
  while (now < 1700000000 && tries < 20) {
    delay(500);
    now = time(nullptr);
    tries++;
  }
  struct tm tmv;
  localtime_r(&now, &tmv);
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
  Serial.printf("[ntp] %s (epoch=%ld)\n", buf, (long)now);
}

void httpGet(const char *url) {
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(url)) {
    Serial.println("[http] begin failed");
    return;
  }
  int code = http.GET();
  String body = http.getString();
  http.end();
  Serial.printf("[http] code=%d body=%s\n", code, body.c_str());
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== w03 NTP + HTTP GET ===");
  connectWiFi();
  if (WiFi.status() == WL_CONNECTED) syncTime();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
    delay(5000);
    return;
  }

  static unsigned long last = 0;
  if (millis() - last > 10000) {
    last = millis();
    time_t now = time(nullptr);
    Serial.printf("[loop] epoch=%ld\n", (long)now);
    httpGet(HEALTH_URL);
  }
  delay(100);
}