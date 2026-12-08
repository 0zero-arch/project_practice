/*
 * LDR + active buzzer bring-up test.
 *
 * LDR:    5V -> LDR -> node A -> 10k -> GND, node A -> A0
 * Buzzer: + -> D4, - -> GND
 *
 * Beeps once at boot, then every 10 s while printing the light level.
 */

const uint8_t PIN_LDR = A0;
const uint8_t PIN_BUZ = 4;

int readLight() {
  long sum = 0;
  for (uint8_t i = 0; i < 8; i++) {
    sum += analogRead(PIN_LDR);
  }
  return (int)(sum / 8);
}

void beep(uint16_t ms) {
  digitalWrite(PIN_BUZ, HIGH);
  delay(ms);
  digitalWrite(PIN_BUZ, LOW);
}

void setup() {
  Serial.begin(9600);
  pinMode(PIN_BUZ, OUTPUT);
  digitalWrite(PIN_BUZ, LOW);
  Serial.println(F("LDR + buzzer test"));
  beep(300);                       // audible confirmation at boot
  Serial.println(F("boot beep done"));
}

void loop() {
  Serial.print(F("A0="));
  Serial.println(readLight());
  delay(500);

  // beep every 10 s as a heartbeat for the buzzer
  static unsigned long lastBeep = 0;
  if (millis() - lastBeep >= 10000) {
    lastBeep = millis();
    Serial.println(F("BEEP"));
    beep(200);
  }
}