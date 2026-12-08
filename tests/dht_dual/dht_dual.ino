/*
 * Dual-protocol DHT bring-up test.
 * Alternates DHT11 / DHT22 reads every 2 s so one upload tells us
 * whether the sensor is an 11 or 22, and whether it responds at all.
 */

#include "DHT.h"

const uint8_t PIN_DHT = 2;
DHT d11(PIN_DHT, DHT11);
DHT d22(PIN_DHT, DHT22);
unsigned long n = 0;

void setup() {
  Serial.begin(9600);
  d11.begin();
  d22.begin();
  Serial.println(F("dual DHT test on D2"));
}

void loop() {
  delay(2000);

  bool use11 = ((n++ % 2) == 0);
  DHT &d = use11 ? d11 : d22;

  float h = d.readHumidity();
  float t = d.readTemperature();

  Serial.print(use11 ? F("DHT11 ") : F("DHT22 "));
  if (isnan(h) || isnan(t)) {
    Serial.println(F("FAIL"));
    return;
  }
  Serial.print(F("T="));
  Serial.print(t, 2);
  Serial.print(F(" H="));
  Serial.print(h, 2);
  Serial.println();
}