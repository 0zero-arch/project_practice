/*
 * Quiet idle: buzzer off, RGB off (common anode).
 * Upload this when you want to leave the board powered but silent.
 */

void setup() {
  pinMode(4, OUTPUT);   // buzzer
  digitalWrite(4, LOW);

  // RGB common anode: HIGH = off
  pinMode(5, OUTPUT); digitalWrite(5, HIGH);
  pinMode(6, OUTPUT); digitalWrite(6, HIGH);
  pinMode(9, OUTPUT); digitalWrite(9, HIGH);

  Serial.begin(9600);
  Serial.println(F("idle: buzzer and RGB off"));
}

void loop() {
}