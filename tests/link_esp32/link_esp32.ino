/*
 * Link test: ESP32 receives JSON lines from Uno on UART2.
 *
 * Wiring:
 *   ESP32 GPIO16 (RX2) <-- 1k/2k divider <-- Uno D8 (TX)
 *   ESP32 GPIO17 (TX2) --> Uno D7 (RX)
 *   ESP32 GND ----------- Uno GND
 *
 * Prints received lines on USB serial (115200) and blinks GPIO2.
 */

const int PIN_RX2 = 16;
const int PIN_TX2 = 17;
const int PIN_LED = 2;

void setup() {
  Serial.begin(115200);              // USB monitor
  Serial2.begin(9600, SERIAL_8N1, PIN_RX2, PIN_TX2);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  Serial.println("link_esp32 ready, waiting for Uno on GPIO16");
}

void loop() {
  static String line;

  while (Serial2.available()) {
    char c = (char)Serial2.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (line.length() > 0) {
        Serial.print("RX: ");
        Serial.println(line);
        digitalWrite(PIN_LED, !digitalRead(PIN_LED));
        line = "";
      }
    } else {
      if (line.length() < 200) line += c;
    }
  }
}