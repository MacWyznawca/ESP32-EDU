/*
 * ETAP 1 (MOD): Krotkie klikniecie (przelaczenie IN1) vs dlugie przytrzymanie > 1.5 s (oba ON / awaryjne oba OFF)
 * Wymagane biblioteki zewnętrzne: BRAK
 * Podłączenie (DOIT ESP32 DEVKIT V1 - 30 pin):
 *   - Przycisk: jedna noga -> GPIO 32, druga -> GND
 *   - Przekaznik 2-kanalowy 5V (ZDJAC zworke JD-VCC!):
 *     JD-VCC -> VIN (5V), VCC -> 3V3, GND -> GND, IN1 -> GPIO 19, IN2 -> GPIO 18
 *   - LED (opcjonalny podglad IN1): GPIO 25 -> 220 Ohm -> Anoda LED -> GND
 */

constexpr uint8_t PIN_BTN    = 32; // 32
constexpr uint8_t PIN_RELAY1 = 19;
constexpr uint8_t PIN_RELAY2 = 18;
constexpr uint8_t PIN_LED    = 25; // 25

constexpr uint8_t RELAY_ON  = LOW;
constexpr uint8_t RELAY_OFF = HIGH;

constexpr uint32_t DEBOUNCE_MS   = 40;
constexpr uint32_t LONG_PRESS_MS = 1500;

bool relay1State = false;
bool relay2State = false;

bool     lastRawReading   = HIGH;
bool     stableBtnState   = HIGH;
uint32_t lastChangeMs     = 0;
uint32_t pressStartMs     = 0;
bool     longPressHandled = false;

void applyOutputs() {
  digitalWrite(PIN_RELAY1, relay1State ? RELAY_ON : RELAY_OFF);
  digitalWrite(PIN_RELAY2, relay2State ? RELAY_ON : RELAY_OFF);
  digitalWrite(PIN_LED,    relay1State ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);

  // Poprawna kolejnosc dla Arduino-ESP32 v3.x (periman wymaga najpierw pinMode)
  pinMode(PIN_RELAY1, OUTPUT);
  digitalWrite(PIN_RELAY1, RELAY_OFF);

  pinMode(PIN_RELAY2, OUTPUT);
  digitalWrite(PIN_RELAY2, RELAY_OFF);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  pinMode(PIN_BTN, INPUT_PULLUP);
  Serial.println("Etap 1 (Mod) gotowy: krotki klik = toggle IN1 | dlugie (>1.5s) = OBA ON / AWARYJNE OFF.");
}

void loop() {
  uint32_t now = millis();
  bool rawReading = digitalRead(PIN_BTN);

  // 1. Debouncing
  if (rawReading != lastRawReading) {
    lastChangeMs = now;
    lastRawReading = rawReading;
  }

  if ((now - lastChangeMs) > DEBOUNCE_MS) {
    if (rawReading != stableBtnState) {
      stableBtnState = rawReading;

      if (stableBtnState == LOW) {
        // Wcisniecie przycisku - startujemy stoper
        pressStartMs = now;
        longPressHandled = false;
      } else {
        // Puszczenie przycisku - krotkie klikniecie TYLKO jesli nie wyzwolilo sie dlugie
        if (!longPressHandled) {
          relay1State = !relay1State;
          applyOutputs();
          Serial.printf("[%lu ms] KROTKI KLIK -> IN1: %s, IN2: %s\n",
                        now, relay1State ? "ON" : "OFF", relay2State ? "ON" : "OFF");
        }
      }
    }
  }

  // 2. Obsluga dlugiego przytrzymania (reaguje od razu po 1.5 s, bez czekania na puszczenie)
  if (stableBtnState == LOW && !longPressHandled && (now - pressStartMs >= LONG_PRESS_MS)) {
    longPressHandled = true;

    if (relay1State || relay2State) {
      // Jesli choc jeden kanal dziala -> wyłaczenie awaryjne obu (ALL OFF)
      relay1State = false;
      relay2State = false;
      Serial.printf("[%lu ms] DLUGIE (>1.5s) -> AWARYJNE WYLACZENIE (ALL OFF)\n", now);
    } else {
      // Jesli oba byly wylaczone -> zalaczamy oba naraz (ALL ON)
      relay1State = true;
      relay2State = true;
      Serial.printf("[%lu ms] DLUGIE (>1.5s) -> ZALACZENIE OBU KANALOW (ALL ON)\n", now);
    }
    applyOutputs();
  }
}