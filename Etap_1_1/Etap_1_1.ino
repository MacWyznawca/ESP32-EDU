/*
 * ETAP 1: Przycisk (INPUT_PULLUP + debounce) + Przekaznik (Active LOW)
 * Wymagane biblioteki zewnętrzne: BRAK
 * Podłączenie:
 *   - Przycisk: jedna noga -> GPIO 32, druga -> GND
 *   - Przekaznik 5V: ZDJAC zworke JD-VCC!
 *     JD-VCC -> VIN (5V), VCC -> 3V3, GND -> GND, IN1 -> GPIO 19
 *   - LED (opcjonalnie podglad): GPIO 25 -> 220 Ohm -> Anoda LED -> GND
 */

constexpr uint8_t PIN_BTN    = 32; // 32
constexpr uint8_t PIN_RELAY1 = 19;
constexpr uint8_t PIN_LED    = 25; // 25

// Moduly z transoptorem sa wyzwalane stanem niskim (Active LOW)
constexpr uint8_t RELAY_ON  = LOW;
constexpr uint8_t RELAY_OFF = HIGH;

constexpr uint32_t DEBOUNCE_MS = 40;

bool relayState       = false;
bool lastRawReading   = HIGH;
bool stableBtnState   = HIGH;
uint32_t lastChangeMs = 0;

void setup() {
  Serial.begin(115200);

  pinMode(PIN_RELAY1, OUTPUT);
  digitalWrite(PIN_RELAY1, RELAY_OFF);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  pinMode(PIN_BTN, INPUT_PULLUP);
  Serial.println("Etap 1 gotowy. Nacisnij przycisk (GPIO 32).");
}

void loop() {
  bool rawReading = digitalRead(PIN_BTN);

  if (rawReading != lastRawReading) {
    lastChangeMs = millis();
    lastRawReading = rawReading;
  }

  if ((millis() - lastChangeMs) > DEBOUNCE_MS) {
    if (rawReading != stableBtnState) {
      stableBtnState = rawReading;

      // Reagujemy na zbocze opadajace (wcisniecie do GND)
      if (stableBtnState == LOW) {
        relayState = !relayState;
        digitalWrite(PIN_RELAY1, relayState ? RELAY_ON : RELAY_OFF);
        digitalWrite(PIN_LED, relayState ? HIGH : LOW);
        Serial.printf("[%lu ms] Przekaznik: %s\n", millis(), relayState ? "ZALACZONY" : "WYLACZONY");
      }
    }
  }
}