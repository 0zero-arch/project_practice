/*
 * WiFi 学习 04：HTTP POST 上报一条温湿度
 *
 * 使用前：复制 secrets.h.example 为 secrets.h，填 WiFi，
 * 并把 DEVICE_TOKEN 换成服务器上的同一个 token（可抄 gateway/secrets.h）。
 *
 * 这条链路和 gateway 完全一样：
 *   ESP32 -> nginx /envmon/api/v1/readings -> FastAPI -> SQLite
 *
 * 成功后打开 http://101.35.163.174/envmon/ 应能看到新数据点。
 */

#include <WiFi.h>
#include <HTTPClient.h>
#include <time.h>
#include "secrets.h"

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.disconnect();  // 烧录复位后清掉 iPhone 侧的旧关联
  delay(300);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("connecting to \"%s\"", WIFI_SSID);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 30000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.printf("WiFi status=%d IP=%s\n",
                (int)WiFi.status(), WiFi.localIP().toString().c_str());
}

void syncTime() {
  configTime(8 * 3600, 0, "ntp.aliyun.com", "cn.pool.ntp.org");
  time_t now = time(nullptr);
  int tries = 0;
  while (now < 1700000000 && tries < 20) {
    delay(500);
    now = time(nullptr);
    tries++;
  }
  Serial.printf("[ntp] epoch=%ld\n", (long)now);
}

bool postReading(float t, float h, int state) {
  char payload[192];
  snprintf(payload, sizeof(payload),
           "{\"device_id\":\"%s\",\"ts\":%ld,\"t\":%.1f,\"h\":%.1f,\"state\":%d}",
           DEVICE_ID, (long)time(nullptr), t, h, state);

  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(API_URL)) {
    Serial.println("[post] begin failed");
    return false;
  }
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Device-Token", DEVICE_TOKEN);

  int code = http.POST((uint8_t *)payload, strlen(payload));
  String body = http.getString();
  http.end();

  Serial.printf("[post] payload=%s\n", payload);
  Serial.printf("[post] code=%d body=%s\n", code, body.c_str());
  return code == 200;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== w04 HTTP POST ===");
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
  static int n = 0;
  if (millis() - last > 10000) {
    last = millis();
    float t = 25.0 + (n % 10) * 0.5;   // 模拟值
    float h = 50.0 + (n % 5);
    int state = (n % 20 == 19) ? 2 : 0;
    postReading(t, h, state);
    n++;
  }
  delay(100);
}