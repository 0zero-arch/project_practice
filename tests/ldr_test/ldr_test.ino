/*
 * LDR bring-up test.
 * Wiring: 5V -> LDR -> node A -> 10k -> GND, node A -> A0
 *
 * Expected: normal light ~300-800, covered <100, bright >900.
 * Prints 8-sample average every 500 ms.
 */

const uint8_t PIN_LDR = A0;

int readLight() {
  long sum = 0;
  for (uint8_t i = 0; i < 8; i++) {
    sum += analogRead(PIN_LDR);
  }
  return (int)(sum / 8);
}

void setup() {
  Serial.begin(9600);
  Serial.println(F("LDR test on A0"));
}

void loop() {
  int v = readLight();
  Serial.print(F("A0="));
  Serial.print(v);
  // rough hint: bright / normal / dark
  if (v > 850)      Serial.println(F("  (bright)"));
  else if (v < 150) Serial.println(F("  (dark)"));
  else              Serial.println(F("  (normal)"));
  delay(500);
}