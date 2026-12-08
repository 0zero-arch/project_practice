/*
 * Link test: Uno -> ESP32 over SoftwareSerial.
 *
 * Wiring:
 *   Uno D8 (TX) --1k--+-- ESP32 GPIO16 (RX2)
 *                     |
 *                   2k
 *                     |
 *                    GND
 *   Uno D7 (RX) -------- ESP32 GPIO17 (TX2)   (3.3V, direct)
 *   Uno GND ------------ ESP32 GND
 *
 * Sends one JSON line per second at 9600 baud.
 * Keeps USB serial CSV output for local monitoring.
 */

#include <SoftwareSerial.h>
#include "DHT.h"

#define DHTTYPE DHT11
const uint8_t PIN_DHT = 2;
const uint8_t PIN_ESP_RX = 7;   // Uno RX  <- ESP32 TX2
const uint8_t PIN_ESP_TX = 8;   // Uno TX  -> divider -> ESP32 RX2

SoftwareSerial espSerial(PIN_ESP_RX, PIN_ESP_TX);
DHT dht(PIN_DHT, DHTTYPE);

void setup() {
  Serial.begin(9600);       // USB debug / CSV
  espSerial.begin(9600);    // link to ESP32
  dht.begin();
  Serial.println(F("link_uno ready"));
  espSerial.println(F("{\"hello\":\"uno\"}"));
}

void loop() {
  static unsigned long last = 0;
  unsigned long now = millis();
  if (now - last < 1000) return;
  last = now;

  float t = dht.readTemperature();
  float h = dht.readHumidity();
  int state = 0;  // link test only

  if (isnan(t) || isnan(h)) {
    Serial.println(F("dht_fail"));
    return;
  }

  // CSV to PC
  Serial.print(now);
  Serial.print(',');
  Serial.print(t, 1);
  Serial.print(',');
  Serial.print(h, 1);
  Serial.println(F(",0"));

  // JSON to ESP32
  espSerial.print(F("{\"ms\":"));
  espSerial.print(now);
  espSerial.print(F(",\"t\":"));
  espSerial.print(t, 1);
  espSerial.print(F(",\"h\":"));
  espSerial.print(h, 1);
  espSerial.print(F(",\"s\":"));
  espSerial.print(state);
  espSerial.println(F("}"));
}