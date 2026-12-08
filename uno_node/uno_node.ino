/*
 * EnvMon Uno node (production)
 *
 * Local duties (must work with no network):
 *   - DHT11 temperature/humidity sampling every 1 s
 *   - Thresholds with hysteresis, RGB (common anode) + active buzzer
 *   - USB serial CSV for local monitoring
 *
 * Uplink:
 *   - JSON line to ESP32 on SoftwareSerial, 9600 8N1
 *     {"ms":12000,"t":25.8,"h":49.0,"s":0}
 *     s: 0 = NORMAL, 1 = WARNING, 2 = ALARM
 *
 * Wiring:
 *   DHT DATA -> D2 (4x47k pull-up to 5V)
 *   RGB R/G/B -> D5/D6/D9 (common anode -> 5V)
 *   Buzzer +  -> D4
 *   Uno D7 (RX) <- ESP32 GPIO17 (TX2), 3.3 V direct
 *   Uno D8 (TX) -> 1k/2k divider -> ESP32 GPIO16 (RX2)
 *   GND common, ESP32 separately powered
 */

#include <SoftwareSerial.h>
#include "DHT.h"

// ------------------- user config -------------------
#define DHTTYPE DHT11
#define RGB_COMMON_ANODE 1
#define BUZZER_ACTIVE 1
#define HAS_LDR 0
// ---------------------------------------------------

const uint8_t PIN_DHT = 2;
const uint8_t PIN_ESP_RX = 7;   // Uno RX  <- ESP32 TX2
const uint8_t PIN_ESP_TX = 8;   // Uno TX  -> divider -> ESP32 RX2
const uint8_t PIN_R = 5;
const uint8_t PIN_G = 6;
const uint8_t PIN_B = 9;
const uint8_t PIN_BUZ = 4;

SoftwareSerial espSerial(PIN_ESP_RX, PIN_ESP_TX);
DHT dht(PIN_DHT, DHTTYPE);

enum State : uint8_t { ST_NORMAL = 0, ST_WARNING = 1, ST_ALARM = 2 };
State currentState = ST_NORMAL;

const unsigned long SAMPLE_MS = 1000;
unsigned long lastSample = 0;
unsigned long dhtErrors = 0;

// Thresholds and hysteresis (same as mvp)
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
  for (uint8_t i = 0; i < 8; i++) sum += analogRead(A0);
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
      setRGB(false, true, false);      // green
      setBuzzer(false);
      break;

    case ST_WARNING:
      setRGB(true, true, false);       // yellow
      setBuzzer((now % 3000) < 120);   // short beep every 3 s
      break;

    case ST_ALARM: {
      bool on = ((now / 250) % 2) == 0;
      setRGB(on, false, false);        // red blink
      setBuzzer(on);
      break;
    }
  }
}

void sendJson(unsigned long now, float t, float h) {
  espSerial.print(F("{\"ms\":"));
  espSerial.print(now);
  espSerial.print(F(",\"t\":"));
  espSerial.print(t, 1);
  espSerial.print(F(",\"h\":"));
  espSerial.print(h, 1);
  espSerial.print(F(",\"s\":"));
  espSerial.print((int)currentState);
  espSerial.println(F("}"));
}

void takeSample(unsigned long now) {
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));  // heartbeat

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
    return;  // never send a frame without a valid reading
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

  sendJson(now, t, h);
}

void setup() {
  Serial.begin(9600);      // USB CSV
  espSerial.begin(9600);   // link to ESP32

  pinMode(PIN_R, OUTPUT);
  pinMode(PIN_G, OUTPUT);
  pinMode(PIN_B, OUTPUT);
  pinMode(PIN_BUZ, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT);

  setRGB(false, true, false);  // green
  setBuzzer(false);

  dht.begin();

  Serial.println(F("EnvMon uno_node"));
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