#include <Arduino.h>
#include "esp_system.h"

#define SOS_NUMBER "+359xxxxxxxxx"

const int GSM_RX = 5, GSM_TX = 4;
const int VPIN = 13;
const float CAL = 3.30 / 3.09;
const float K = (9.4 + 4.7) / 4.7 * CAL;

#ifdef RGB_BUILTIN
const int LED_PIN = RGB_BUILTIN;
#else
const int LED_PIN = 48;
#endif

enum Mode { M_MODULE, M_NET, M_SENDING, M_OK, M_FAIL, M_BROWNOUT };
Mode mode = M_MODULE;

float vMin = 99, vMax = 0;
uint32_t lastColor = 0xFFFFFFFF;

void led(uint8_t r, uint8_t g, uint8_t b) {
  uint32_t c = ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
  if (c == lastColor) return;
  lastColor = c;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(LED_PIN, r, g, b);
#else
  neopixelWrite(LED_PIN, r, g, b);
#endif
}

void updateLed() {
  unsigned long t = millis();
  bool on;
  switch (mode) {
    case M_MODULE:   on = (t % 1000) < 200; led(0, 0, on ? 30 : 0); break;
    case M_NET:      on = (t % 1000) < 200; led(on ? 30 : 0, on ? 20 : 0, 0); break;
    case M_SENDING:  led(30, 0, 30); break;
    case M_OK:       led(0, 30, 0); break;
    case M_FAIL:     led(30, 0, 0); break;
    case M_BROWNOUT: on = (t % 300) < 150; led(on ? 30 : 0, 0, 0); break;
  }
}

void sampleV() {
  float v = analogReadMilliVolts(VPIN) / 1000.0 * K;
  if (v < vMin) vMin = v;
  if (v > vMax) vMax = v;
}

void resetMinMax() { vMin = 99; vMax = 0; }

void work(unsigned long ms) {
  unsigned long t0 = millis();
  while (millis() - t0 < ms) { sampleV(); updateLed(); }
}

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
    updateLed();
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

bool waitNetwork(unsigned long ms) {
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    String r = at("AT+CEREG?", 2000);
    int i = r.indexOf("+CEREG:");
    if (i >= 0) {
      int comma = r.indexOf(',', i);
      if (comma > 0) {
        int stat = r.substring(comma + 1).toInt();
        if (stat == 1 || stat == 5) return true;
      }
    }
    work(3000);
  }
  return false;
}

bool sendSms(const char* text) {
  while (Serial2.available()) Serial2.read();
  Serial2.print("AT+CMGS=\"" SOS_NUMBER "\"\r");
  String r = waitResp(5000, true);
  if (r.indexOf('>') < 0) {
    Serial2.write((uint8_t)27);
    Serial.println("Не дойде '>'.");
    return false;
  }
  Serial2.print(text);
  Serial2.write((uint8_t)0x1A);
  r = waitResp(70000, false);
  Serial.println(r);
  return r.indexOf("+CMGS:") >= 0;
}

const char* reasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "POWERON";
    case ESP_RST_EXT:      return "EXT";
    case ESP_RST_SW:       return "SW";
    case ESP_RST_PANIC:    return "PANIC";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "WDT";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    default:               return "DRUGO";
  }
}

void setup() {
  Serial.begin(115200);
  esp_reset_reason_t why = esp_reset_reason();
  Serial2.begin(115200, SERIAL_8N1, GSM_RX, GSM_TX);
  led(0, 0, 0);
  Serial.printf("\n=== Тест 6 === рестарт: %s\n", reasonName(why));

  if (why == ESP_RST_BROWNOUT) {
    mode = M_BROWNOUT;
    Serial.println("!! Рестарт от спад на напрежението.");
    return;
  }

  mode = M_MODULE;
  bool ok = false;
  unsigned long t0 = millis();
  while (!ok && millis() - t0 < 30000) {
    ok = at("AT", 500).indexOf("OK") >= 0;
    if (!ok) work(1000);
  }
  if (!ok) { mode = M_FAIL; Serial.println("!! Модулът не отговаря."); return; }
  at("ATE0");
  at("AT+CMGF=1");
  at("AT+CSCS=\"GSM\"");

  mode = M_NET;
  if (!waitNetwork(180000)) { mode = M_FAIL; Serial.println("!! Няма мрежа."); return; }

  resetMinMax();
  work(2000);
  float preMin = vMin, preMax = vMax;

  mode = M_SENDING;
  char msg[160];
  snprintf(msg, sizeof(msg),
           "Test 6: ESP32 i 4G samo ot adaptera 12V. Predi SMS: min %.2f V, maks %.2f V. Restart: %s",
           preMin, preMax, reasonName(why));
  resetMinMax();
  bool ok1 = sendSms(msg);
  work(3000);
  float smsMin = vMin, smsMax = vMax;
  Serial.printf("ПО ВРЕМЕ НА SMS 1: мин %.2f V | макс %.2f V\n", smsMin, smsMax);

  bool ok2 = false;
  if (ok1) {
    work(5000);
    snprintf(msg, sizeof(msg),
             "Test 6: po vreme na SMS 1: min %.2f V, maks %.2f V. ESP32 ne se e restartiral.",
             smsMin, smsMax);
    ok2 = sendSms(msg);
  }

  mode = (ok1 && ok2) ? M_OK : M_FAIL;
  Serial.println(mode == M_OK ? "ГОТОВО: 2 SMS изпратени." : "!! SMS не е изпратен.");
}

void loop() {
  sampleV();
  updateLed();
}