/*
 * WiFi 学习 01：扫描周围 WiFi
 *
 * 目标：不填任何账号密码，先确认 ESP32-S3 的 2.4GHz 射频工作正常。
 * 注意：ESP32-S3 只支持 2.4GHz，扫不到 5GHz 网络是正常的。
 *
 * 烧录：COM3，115200 打开串口监视器。
 */

#include <WiFi.h>

void setup() {
  Serial.begin(115200);
  delay(1000);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);

  Serial.println();
  Serial.println("=== WiFi scan start ===");
  Serial.print("MAC: ");
  Serial.println(WiFi.macAddress());
}

void loop() {
  Serial.println("scanning...");
  int n = WiFi.scanNetworks();  // 同步扫描，约 2~3 秒

  if (n <= 0) {
    Serial.println("no network found");
  } else {
    Serial.printf("found %d networks\n", n);
    Serial.println(" #  RSSI  CH  SEC      SSID");
    for (int i = 0; i < n; i++) {
      String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) ssid = "(hidden)";
      Serial.printf("%2d  %4d  %2d  %-8s %s\n",
                    i + 1,
                    WiFi.RSSI(i),
                    WiFi.channel(i),
                    WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "locked",
                    ssid.c_str());
    }
  }

  WiFi.scanDelete();
  Serial.println("--- wait 5s ---");
  delay(5000);
}