/*
 * WiFi 学习 02：连接 WiFi
 *
 * 使用前：
 *   1. 把 secrets.h.example 复制成同目录下的 secrets.h
 *   2. 填好 WIFI_SSID / WIFI_PASS（必须是 2.4GHz 网络）
 *
 * 预期输出：连接成功后打印 IP、网关、RSSI、信道、MAC。
 */

#include <WiFi.h>
#include "secrets.h"

unsigned long lastPrint = 0;

void printNetworkInfo() {
  Serial.println("--- connected ---");
  Serial.printf("SSID   : %s\n", WiFi.SSID().c_str());
  Serial.printf("IP     : %s\n", WiFi.localIP().toString().c_str());
  Serial.printf("gateway: %s\n", WiFi.gatewayIP().toString().c_str());
  Serial.printf("DNS    : %s\n", WiFi.dnsIP().toString().c_str());
  Serial.printf("RSSI   : %d dBm\n", WiFi.RSSI());
  Serial.printf("channel: %d\n", WiFi.channel());
  Serial.printf("MAC    : %s\n", WiFi.macAddress().c_str());
  Serial.println("-----------------");
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);  // 不把凭据写进 NVS，改代码即可

  // 先扫描，按大小写不敏感匹配目标 SSID（iOS 热点名大小写容易记错）
  String target = WIFI_SSID;
  Serial.println("scanning for target SSID...");
  int n = WiFi.scanNetworks();
  bool found = false;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    Serial.printf("  %-28s RSSI=%d ch=%d\n", s.c_str(), WiFi.RSSI(i), WiFi.channel(i));
    if (s.equalsIgnoreCase(WIFI_SSID)) {
      target = s;
      found = true;
    }
  }
  WiFi.scanDelete();
  if (found) Serial.printf("target matched: \"%s\"\n", target.c_str());
  else Serial.println("target SSID not found in scan, trying as written");

  Serial.printf("connecting to \"%s\" ...\n", target.c_str());
  WiFi.begin(target.c_str(), WIFI_PASS);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    printNetworkInfo();
  } else {
    Serial.printf("connect failed, status=%d\n", (int)WiFi.status());
    Serial.println("check: SSID/密码是否正确、是否为 2.4GHz、信号是否太弱");
    Serial.println("scanning nearby networks for diagnosis...");
    int n = WiFi.scanNetworks();
    for (int i = 0; i < n; i++) {
      Serial.printf("  %-28s RSSI=%d ch=%d %s\n",
                    WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i),
                    WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "locked");
    }
    WiFi.scanDelete();
  }
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    if (millis() - lastPrint > 5000) {
      lastPrint = millis();
      Serial.printf("online  IP=%s  RSSI=%d dBm\n",
                    WiFi.localIP().toString().c_str(), WiFi.RSSI());
    }
  } else {
    Serial.println("disconnected, reconnecting...");
    WiFi.reconnect();
    delay(5000);
  }
}