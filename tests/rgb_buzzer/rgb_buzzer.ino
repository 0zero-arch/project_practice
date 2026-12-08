/*
 * RGB LED + active buzzer bring-up test.
 *
 * Wiring (common cathode assumed):
 *   RGB longest pin -> GND
 *   R -> 220R -> D5, G -> 220R -> D6, B -> 220R -> D9
 *   Buzzer + -> D4, - -> GND
 *
 * If the LED stays dark in every step, it is common anode:
 * change COMMON_ANODE to 1 and re-upload (or swap common pin to 5V).
 *
 * Serial prints the current step so you can match it with what you see:
 *   R -> G -> B -> ALL -> BEEP
 */

#define COMMON_ANODE 1   // 0 = common cathode, 1 = common anode

const uint8_t PIN_R = 5;
const uint8_t PIN_G = 6;
const uint8_t PIN_B = 9;
const uint8_t PIN_BUZ = 4;

void setRGB(bool r, bool g, bool b) {
  if (COMMON_ANODE) {
    r = !r; g = !g; b = !b;
  }
  digitalWrite(PIN_R, r ? HIGH : LOW);
  digitalWrite(PIN_G, g ? HIGH : LOW);
  digitalWrite(PIN_B, b ? HIGH : LOW);
}

void step(const __FlashStringHelper *name, bool r, bool g, bool b) {
  Serial.println(name);
  setRGB(r, g, b);
  delay(800);
}

void setup() {
  Serial.begin(9600);
  pinMode(PIN_R, OUTPUT);
  pinMode(PIN_G, OUTPUT);
  pinMode(PIN_B, OUTPUT);
  pinMode(PIN_BUZ, OUTPUT);
  digitalWrite(PIN_BUZ, LOW);
  Serial.println(F("RGB + buzzer test"));
}

void loop() {
  step(F("R"),   true,  false, false);
  step(F("G"),   false, true,  false);
  step(F("B"),   false, false, true);
  step(F("ALL"), true,  true,  true);

  setRGB(false, false, false);
  delay(1500);
}