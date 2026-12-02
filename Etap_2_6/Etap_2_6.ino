/*
 * ETAP 6: Lokalny sterownik Smart Home oparty na FreeRTOS (Tasks + Mutex)
 * Wymagane biblioteki (zainstalowane w Etapach 4 i 5B):
 *   - "OneWire"
 *   - "DallasTemperature"
 *   - "Adafruit BMP280 Library"
 *   - "Adafruit SSD1306" (+ "Adafruit GFX Library")
 *   (FreeRTOS jest wbudowany w rdzen esp32 by Espressif Systems)
 *
 * Dzialanie:
 *   - TaskSensors (Core 1): co 2s czyta DS18B20 i BMP280, aktualizuje wspolna strukture i OLED
 *   - TaskControl (Core 1): co 50ms obsluguje przycisk (tryb AUTO/MANUAL), PIR oraz
 *     termostat z histereza (przekaznik ON przy T >= 26.0 C, OFF przy T <= 25.0 C)
 */

#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// --- MAPA PINOW ---
constexpr uint8_t PIN_ONEWIRE = 4;
constexpr uint8_t PIN_SDA     = 21;
constexpr uint8_t PIN_SCL     = 22;
constexpr uint8_t PIN_BTN     = 32;
constexpr uint8_t PIN_PIR     = 35;
constexpr uint8_t PIN_RELAY1  = 19;
constexpr uint8_t PIN_LED_R   = 25;
constexpr uint8_t PIN_LED_G   = 26;

constexpr uint8_t RELAY_ON  = LOW;
constexpr uint8_t RELAY_OFF = HIGH;

// Progi termostatu (histereza 1.0 C zapobiega "klapaniu" przekaznika)
constexpr float TEMP_HIGH_ON  = 26.0f;
constexpr float TEMP_LOW_OFF  = 25.0f;

// --- WSPOLNY STAN CHRONIONY MUTEXEM ---
struct SystemState {
  float tempDs18    = NAN;
  float tempBmp     = NAN;
  float pressHpa    = NAN;
  bool  pirMotion   = false;
  bool  manualMode  = false;
  bool  relayActive = false;
};

SystemState gState;
SemaphoreHandle_t stateMutex = nullptr;

// --- OBIEKTY SPRZETOWE ---
OneWire oneWire(PIN_ONEWIRE);
DallasTemperature ds18b20(&oneWire);
Adafruit_BMP280 bmp;
Adafruit_SSD1306 display(128, 64, &Wire, -1);

// =========================================================================
// ZADANIE 1: Odczyt czujnikow (wolne I/O) + odswiezanie OLED
// =========================================================================
void taskSensors(void* pvParameters) {
  bool bmpOk = bmp.begin(0x76) || bmp.begin(0x77);
  bool oledOk = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);

  ds18b20.begin();
  ds18b20.setResolution(12);
  ds18b20.setWaitForConversion(false);

  for (;;) {
    // 1. Rozpoczecie konwersji DS18B20 i nieblokujace oddanie CPU na 750 ms
    ds18b20.requestTemperatures();
    vTaskDelay(pdMS_TO_TICKS(750));

    float tDs = ds18b20.getTempCByIndex(0);
    if (tDs == DEVICE_DISCONNECTED_C) tDs = NAN;

    float tBmp = bmpOk ? bmp.readTemperature() : NAN;
    float pHpa = bmpOk ? (bmp.readPressure() / 100.0f) : NAN;

    // 2. Bezpieczny zapis wynikow i pobranie kopii stanu do wyswietlenia
    SystemState snap;
    if (xSemaphoreTake(stateMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      gState.tempDs18 = tDs;
      gState.tempBmp  = tBmp;
      gState.pressHpa = pHpa;
      snap = gState;
      xSemaphoreGive(stateMutex);
    }

    // 3. Aktualizacja OLED
    if (oledOk) {
      display.clearDisplay();
      display.setTextColor(SSD1306_WHITE);
      display.setTextSize(1);
      display.setCursor(0, 0);
      display.printf("TRYB: %s | PIR:%d", snap.manualMode ? "MAN " : "AUTO", snap.pirMotion);
      display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

      display.setCursor(0, 16);
      display.printf("DS18: %.2f C", snap.tempDs18);
      display.setCursor(0, 28);
      display.printf("BMP:  %.1f C / %.0fhPa", snap.tempBmp, snap.pressHpa);

      display.setTextSize(2);
      display.setCursor(0, 44);
      display.printf("REL: %s", snap.relayActive ? "ON" : "OFF");
      display.display();
    }

    Serial.printf("[Sensors] DS=%.2f C, BMP=%.1f C, P=%.1f hPa, Heap=%u B\n",
                  snap.tempDs18, snap.tempBmp, snap.pressHpa, ESP.getFreeHeap());

    vTaskDelay(pdMS_TO_TICKS(1250)); // laczny cykl ~2000 ms
  }
}

// =========================================================================
// ZADANIE 2: Szybka obsluga przycisku, PIR i logiki termostatu (co 50 ms)
// =========================================================================
void taskControl(void* pvParameters) {
  bool lastBtn = HIGH;

  for (;;) {
    bool btn = digitalRead(PIN_BTN);
    bool pir = digitalRead(PIN_PIR);
    bool btnPressed = (lastBtn == HIGH && btn == LOW);
    lastBtn = btn;

    if (xSemaphoreTake(stateMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      gState.pirMotion = pir;

      if (btnPressed) {
        // Przycisk przelacza tryb AUTO <-> MANUAL (i w manualu wymusza ON)
        gState.manualMode = !gState.manualMode;
        if (gState.manualMode) {
          gState.relayActive = true;
        }
        Serial.printf("[Control] Zmiana trybu na: %s\n", gState.manualMode ? "MANUAL" : "AUTO");
      }

      // Logika termostatu z histereza (tylko w trybie AUTO, jesli czujnik sprawny)
      if (!gState.manualMode && !isnan(gState.tempDs18)) {
        if (gState.tempDs18 >= TEMP_HIGH_ON) {
          gState.relayActive = true;
        } else if (gState.tempDs18 <= TEMP_LOW_OFF) {
          gState.relayActive = false;
        }
      }

      // Fizyczne wysterowanie wyjsc
      digitalWrite(PIN_RELAY1, gState.relayActive ? RELAY_ON : RELAY_OFF);
      digitalWrite(PIN_LED_R,  gState.relayActive ? HIGH : LOW);
      digitalWrite(PIN_LED_G,  gState.pirMotion   ? HIGH : LOW);

      xSemaphoreGive(stateMutex);
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);

  digitalWrite(PIN_RELAY1, RELAY_OFF);
  pinMode(PIN_RELAY1, OUTPUT);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_BTN, INPUT_PULLUP);
  pinMode(PIN_PIR, INPUT);

  stateMutex = xSemaphoreCreateMutex();

  // Przypinamy oba zadania do Core 1 (Core 0 zostaje czysty dla Wi-Fi/MQTT w Dniu 3)
  xTaskCreatePinnedToCore(taskSensors, "TaskSensors", 4096, nullptr, 1, nullptr, 1);
  xTaskCreatePinnedToCore(taskControl, "TaskControl", 3072, nullptr, 2, nullptr, 1);

  Serial.println("Etap 6 (FreeRTOS) uruchomiony. Sprobuj ogrzac DS18B20 palcami > 26 C.");
}

void loop() {
  // Pusta petla - cala prace wykonuja zadania FreeRTOS
  vTaskDelay(pdMS_TO_TICKS(1000));
}