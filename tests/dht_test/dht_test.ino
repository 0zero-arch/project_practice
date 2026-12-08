/*
 * DHT bring-up test for Engineering Cognition Practice
 * Prints one line every 2 s; use to verify wiring + sensor type.
 *
 * Wiring (4-pin bare DHT):
 *   pin1 VCC -> 5V, pin2 DATA -> D2, pin3 NC, pin4 GND
 *   10k pull-up between VCC and DATA
 */

#include "DHT.h"

#define DHTTYPE DHT22   // try DHT11 first; switch to DHT22 if all reads are nan
const uint8_t PIN_DHT = 2;

DHT dht(PIN_DHT, DHTTYPE);

void setup() {
  Serial.begin(9600);
  pinMode(LED_BUILTIN, OUTPUT);
  dht.begin();
  Serial.println(F("DHT test start"));
#if DHTTYPE == DHT11
  Serial.println(F("type=DHT11"));
#else
  Serial.println(F("type=DHT22"));
#endif
}

void loop() {
  delay(2000);

  float h = dht.readHumidity();
  float t = dht.readTemperature();

  if (isnan(h) || isnan(t)) {
    digitalWrite(LED_BUILTIN, LOW);
    Serial.println(F("read_failed"));
    return;
  }

  digitalWrite(LED_BUILTIN, HIGH);
  Serial.print(F("T="));
  Serial.print(t, 2);
  Serial.print(F(" C  H="));
  Serial.print(h, 2);
  Serial.println(F(" %"));
}