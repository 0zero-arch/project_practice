/*
 * Raw DHT line diagnostic: no library.
 * Sends the start signal (low 20 ms) then measures the three
 * response pulses. A live DHT should answer with ~80 us low + ~80 us high.
 *
 * Expected with sensor present: hi=20..60  lo=60..120  hi2=60..120
 * No sensor / wrong pin:        hi=200 (timeout)  lo=0  hi2=0
 */

const uint8_t PIN_DHT = 2;
const unsigned long TIMEOUT_US = 200;

void setup() {
  Serial.begin(9600);
  Serial.println(F("raw DHT pulse test on D2"));
}

void loop() {
  // start signal
  pinMode(PIN_DHT, OUTPUT);
  digitalWrite(PIN_DHT, LOW);
  delay(20);
  pinMode(PIN_DHT, INPUT_PULLUP);
  delayMicroseconds(30);

  int idle = digitalRead(PIN_DHT);                          // 1 = pulled high, 0 = held low
  unsigned long lo   = pulseIn(PIN_DHT, LOW,  TIMEOUT_US);  // response low
  unsigned long hi2  = pulseIn(PIN_DHT, HIGH, TIMEOUT_US);  // response high

  Serial.print(F("idle="));
  Serial.print(idle);
  Serial.print(F(" lo="));
  Serial.print(lo);
  Serial.print(F(" hi2="));
  Serial.println(hi2);

  delay(1000);
}