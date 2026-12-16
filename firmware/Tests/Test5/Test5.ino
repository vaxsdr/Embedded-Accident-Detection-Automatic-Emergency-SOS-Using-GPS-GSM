#include <Arduino.h>

#define SOS_NUMBER "+359xxxxxxxxx"

const int GSM_RX = 5, GSM_TX = 4;
const int VPIN = 13;
const float CAL = 3.30 / 3.09;
const float K = (9.4 + 4.7) / 4.7 * CAL;

float vMin = 99, vMax = 0;
unsigned long lastPrint = 0;

void sampleV() {
  float v = analogReadMilliVolts(VPIN) / 1000.0 * K;
  if (v < vMin) vMin = v;
  if (v > vMax) vMax = v;
}

void resetMinMax() { vMin = 99; vMax = 0; }

String waitResp(unsigned long ms, bool stopOnPrompt) {
  String got;
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    while (Serial2.available()) {
      char c = Serial2.read();
      if (c) got += c;
    }
    if (got.indexOf("OK\r\n") >= 0 || got.indexOf("ERROR") >= 0) break;
    if (stopOnPrompt && got.indexOf('>') >= 0) break;
    sampleV();
  }
  return got;
}

String at(const char* cmd, unsigned long ms = 2000) {
  while (Serial2.available()) Serial2.read();
  Serial2.print(cmd);
  Serial2.write('\r');
  String r = waitResp(ms, false);
  Serial.printf(">>> %s\n%s\n", cmd, r.c_str());
  return r;
}

void sendSmsTest() {
  Serial.println("\n=== Тест 5: SMS + напрежение ===");
  at("AT+CMGF=1");
  at("AT+CSCS=\"GSM\"");

  resetMinMax();
  unsigned long t0 = millis();
  while (millis() - t0 < 2000) sampleV();
  Serial.printf("ПРЕДИ SMS:       мин %.2f V | макс %.2f V\n", vMin, vMax);

  resetMinMax();
  while (Serial2.available()) Serial2.read();
  Serial2.print("AT+CMGS=\"" SOS_NUMBER "\"\r");
  String r = waitResp(5000, true);
  if (r.indexOf('>') < 0) {
    Serial.println("Не дойде '>' - модулът не отговаря.");
    return;
  }
  Serial2.print("Test 5 - zahranvane ot AMSR2");
  Serial2.write((uint8_t)0x1A);
  r = waitResp(70000, false);
  t0 = millis();
  while (millis() - t0 < 3000) sampleV();
  Serial.println(r);
  Serial.printf("ПО ВРЕМЕ НА SMS: мин %.2f V | макс %.2f V\n", vMin, vMax);
  Serial.println(r.indexOf("+CMGS:") >= 0 ? "SMS ИЗПРАТЕН." : "SMS НЕ Е ИЗПРАТЕН.");
  resetMinMax();
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, GSM_RX, GSM_TX);
  delay(500);
  Serial.println("\n=== Тест 5 ===");
  bool ok = false;
  for (int i = 0; i < 20 && !ok; i++) {
    ok = at("AT", 500).indexOf("OK") >= 0;
    if (!ok) delay(1000);
  }
  if (!ok) Serial.println("!! Модулът не отговаря (захранване? GND? TX/RX?)");
  at("ATE0");
  at("AT+CMEE=2");
  at("AT+CEREG?");
  Serial.println("Напиши t и Enter за тестов SMS.");
}

void loop() {
  sampleV();
  if (millis() - lastPrint >= 1000) {
    lastPrint = millis();
    Serial.printf("5V шина: мин %.2f V | макс %.2f V\n", vMin, vMax);
    resetMinMax();
  }
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 't') sendSmsTest();
  }
}