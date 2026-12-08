/*
 * Engineering Cognition Practice - Project A - MVP
 * Board: Arduino Uno R3
 *
 * Hardware:
 *   DHT11/DHT22 (4-pin bare) + 10k pull-up
 *   LDR + 10k voltage divider
 *   RGB LED (common cathode or common anode)
 *   Active buzzer
 *   Serial CSV output (9600 baud)
 *
 * Wiring:
 *   DHT:    VCC -> 5V, DATA -> D2, GND -> GND, 10k between VCC and DATA
 *   LDR:    5V -> LDR -> A0 -> 10k -> GND
 *   RGB:    common -> GND (or 5V if common anode)
 *           R -> 220R -> D5, G -> 220R -> D6, B -> 220R -> D9
 *   Buzzer: + -> D4, - -> GND
 *
 * Config:
 *   DHTTYPE          : DHT11 or DHT22
 *   RGB_COMMON_ANODE : 0 = common cathode, 1 = common anode
 *   BUZZER_ACTIVE    : 1 = active buzzer, 0 = passive buzzer (uses tone)
 *
 * Output CSV:
 *   ms,temp_c,hum_pct,light_raw,state,dht_errors
 *   state: 0 = NORMAL, 1 = WARNING, 2 = ALARM
 */

#include "DHT.h"

// ------------------- user config -------------------
#define DHTTYPE DHT11        // change to DHT22 if needed
#define RGB_COMMON_ANODE 1   // 0 = common cathode, 1 = common anode
#define BUZZER_ACTIVE 1      // 1 = active buzzer, 0 = passive
#define HAS_LDR 0            // 0 = LDR not installed (light logged as -1)
// ---------------------------------------------------

const uint8_t PIN_DHT = 2;
const uint8_t PIN_LDR = A0;
const uint8_t PIN_R = 5;
const uint8_t PIN_G = 6;
const uint8_t PIN_B = 9;
const uint8_t PIN_BUZ = 4;

DHT dht(PIN_DHT, DHTTYPE);

enum State : uint8_t { ST_NORMAL = 0, ST_WARNING = 1, ST_ALARM = 2 };
State currentState = ST_NORMAL;

const unsigned long SAMPLE_MS = 2000;
unsigned long lastSample = 0;
unsigned long dhtErrors = 0;

// Thresholds and hysteresis
const float TEMP_WARN = 30.0;
const float TEMP_ALARM = 32.0;
const float HUM_WARN = 70.0;
const float HUM_ALARM = 80.0;
const float HYST_T = 1.0;
const float HYST_H = 3.0;

void setRGB(bool r, bool g, bool b) {
  if (RGB_COMMON_ANODE) {
    r = !r;
    g = !g;
    b = !b;
  }
  digitalWrite(PIN_R, r ? HIGH : LOW);
  digitalWrite(PIN_G, g ? HIGH : LOW);
  digitalWrite(PIN_B, b ? HIGH : LOW);
}

void setBuzzer(bool on) {
#if BUZZER_ACTIVE
  digitalWrite(PIN_BUZ, on ? HIGH : LOW);
#else
  if (on) {
    tone(PIN_BUZ, 2000);
  } else {
    noTone(PIN_BUZ);
  }
#endif
}

#if HAS_LDR
int readLight() {
  long sum = 0;
  for (uint8_t i = 0; i < 8; i++) {
    sum += analogRead(PIN_LDR);
  }
  return (int)(sum / 8);
}
#endif

State nextState(float t, float h) {
  bool alarmNow = (t >= TEMP_ALARM) || (h >= HUM_ALARM);
  bool warnNow = (t >= TEMP_WARN) || (h >= HUM_WARN);
  bool alarmClear = (t < TEMP_ALARM - HYST_T) && (h < HUM_ALARM - HYST_H);
  bool warnClear = (t < TEMP_WARN - HYST_T) && (h < HUM_WARN - HYST_H);

  if (currentState == ST_ALARM) {
    if (!alarmClear) return ST_ALARM;
    if (warnNow) return ST_WARNING;
    return ST_NORMAL;
  }

  if (currentState == ST_WARNING) {
    if (alarmNow) return ST_ALARM;
    if (warnClear) return ST_NORMAL;
    return ST_WARNING;
  }

  if (alarmNow) return ST_ALARM;
  if (warnNow) return ST_WARNING;
  return ST_NORMAL;
}

void updateOutputs(unsigned long now) {
  switch (currentState) {
    case ST_NORMAL:
      setRGB(false, true, false);   // green
      setBuzzer(false);
      break;

    case ST_WARNING:
      setRGB(true, true, false);    // yellow
      setBuzzer((now % 3000) < 120); // short beep every 3 s
      break;

    case ST_ALARM: {
      bool on = ((now / 250) % 2) == 0;
      setRGB(on, false, false);     // red blink
      setBuzzer(on);
      break;
    }
  }
}

void takeSample(unsigned long now) {
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN)); // heartbeat

  float t = dht.readTemperature();
  float h = dht.readHumidity();
#if HAS_LDR
  int light = readLight();
#else
  int light = -1;  // LDR not installed
#endif

  if (isnan(t) || isnan(h)) {
    dhtErrors++;
    Serial.print(now);
    Serial.print(F(",nan,nan,"));
    Serial.print(light);
    Serial.print(',');
    Serial.print((int)currentState);
    Serial.print(',');
    Serial.println(dhtErrors);
    return;
  }

  currentState = nextState(t, h);

  Serial.print(now);
  Serial.print(',');
  Serial.print(t, 2);
  Serial.print(',');
  Serial.print(h, 2);
  Serial.print(',');
  Serial.print(light);
  Serial.print(',');
  Serial.print((int)currentState);
  Serial.print(',');
  Serial.println(dhtErrors);
}

void setup() {
  Serial.begin(9600);

  pinMode(PIN_R, OUTPUT);
  pinMode(PIN_G, OUTPUT);
  pinMode(PIN_B, OUTPUT);
  pinMode(PIN_BUZ, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT);

  setRGB(false, true, false);
  setBuzzer(false);

  dht.begin();

  Serial.println(F("MVP env monitor"));
  Serial.println(F("ms,temp_c,hum_pct,light_raw,state,dht_errors"));
}

void loop() {
  unsigned long now = millis();

  updateOutputs(now);

  if (now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    takeSample(now);
  }
}
