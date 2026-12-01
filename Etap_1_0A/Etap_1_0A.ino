/*
 * ETAP 0A: Przycisk wbudowany i dioda zewnętrzna
 * Wymagane biblioteki zewnętrzne: BRAK
 * Podłączenie:
 *   - LED GPIO 25 -> 220 Ohm -> Anoda LED -> GND
 */

constexpr uint8_t PIN_LED    = 2; // GPIO2 - LED wbudowany, 
                                  // GPIO25 LED zewnętrzny
constexpr uint8_t PIN_BTN    = 0; // Przycisk BOOT na płytce

constexpr uint8_t LED_ON  = HIGH;
constexpr uint8_t LED_OFF = LOW;

constexpr uint32_t DEBOUNCE_MS = 40;

bool ledState       = false;
bool lastRawReading   = HIGH;
bool stableBtnState   = HIGH;
uint32_t lastChangeMs = 0;

void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LED_OFF);

  pinMode(PIN_BTN, INPUT_PULLUP);
  Serial.println("Etap 0A gotowy. Nacisnij przycisk (BOOT).");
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
        ledState = !ledState;
        digitalWrite(PIN_LED, ledState ? LED_ON : LED_OFF);
        Serial.printf("[%lu ms] LED: %s\n", millis(), ledState ? "Świeci" : "Zgaszona");
      }
    }
  }
}