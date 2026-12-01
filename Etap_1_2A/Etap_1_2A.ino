/*
 * ETAP 2 (MOD 1): PIR HC-SR501 + regulacja czasu podtrzymania potencjometrem (ADC1)
 * Wymagane biblioteki zewnętrzne: BRAK
 * Podłączenie (bez zmian względem bazowego Etapu 2):
 *   - Potencjometr B10K: skrajne -> 3V3 i GND, srodkowy -> GPIO 34 (ADC1)
 *   - PIR HC-SR501: VCC -> VIN (5V!), GND -> GND, OUT -> GPIO 35
 *   - Przekaznik IN1 -> GPIO 19 (Active LOW)
 */

constexpr uint8_t PIN_POT    = 34;
constexpr uint8_t PIN_PIR    = 35;
constexpr uint8_t PIN_RELAY1 = 19;

constexpr uint8_t RELAY_ON   = LOW;
constexpr uint8_t RELAY_OFF  = HIGH;

// Zakres regulacji czasu podtrzymania (w ms) - wygodny do testow na zajeciach
constexpr uint32_t MIN_HOLD_MS       = 3000;   // 3 s
constexpr uint32_t MAX_HOLD_MS       = 30000;  // 30 s
constexpr uint32_t PRINT_INTERVAL_MS = 500;

bool     relayActive  = false;
uint32_t lastMotionMs = 0;
uint32_t lastPrintMs  = 0;

uint32_t readAdcAveragedMv(uint8_t pin, uint8_t samples = 16) {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < samples; i++) {
    sum += analogReadMilliVolts(pin);
  }
  return sum / samples;
}

void setup() {
  Serial.begin(115200);

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_POT, ADC_11db);

  pinMode(PIN_PIR, INPUT);

  gpio_set_level((gpio_num_t)PIN_RELAY1, RELAY_OFF);
  pinMode(PIN_RELAY1, OUTPUT);
 // digitalWrite(PIN_RELAY1, RELAY_OFF);

  Serial.println("Etap 2 (Mod 1) gotowy. Ustaw czas potencjometrem (3-30 s) i porusz reka przed PIR.");
}

void loop() {
  uint32_t now = millis();

  // 1. Przeliczenie napiecia z potencjometru (0..3100 mV) na czas podtrzymania
  uint32_t mv = readAdcAveragedMv(PIN_POT, 16);
  uint32_t holdTimeMs = map(constrain(mv, 0, 3100), 0, 3100, MIN_HOLD_MS, MAX_HOLD_MS);

  // 2. Obsluga PIR z podtrzymaniem resetowanym kazdym kolejnym ruchem (retrigger)
  bool motion = digitalRead(PIN_PIR);

  if (motion) {
    lastMotionMs = now; // odswiezamy znacznik czasu tak dlugo, jak trwa ruch
    if (!relayActive) {
      relayActive = true;
      digitalWrite(PIN_RELAY1, RELAY_ON);
      Serial.printf("[%lu ms] RUCH -> Przekaznik ON (podtrzymanie: %.1f s)\n",
                    now, holdTimeMs / 1000.0f);
    }
  } else if (relayActive && (now - lastMotionMs >= holdTimeMs)) {
    relayActive = false;
    digitalWrite(PIN_RELAY1, RELAY_OFF);
    Serial.printf("[%lu ms] Czas minal -> Przekaznik OFF\n", now);
  }

  // 3. Log diagnostyczny co 500 ms (z odliczaniem pozostalego czasu)
  if (now - lastPrintMs >= PRINT_INTERVAL_MS) {
    lastPrintMs = now;

    uint32_t remainingMs = 0;
    if (relayActive) {
      uint32_t elapsed = now - lastMotionMs;
      remainingMs = (elapsed < holdTimeMs) ? (holdTimeMs - elapsed) : 0;
    }

    Serial.printf("Pot: %4lu mV | Ustawiono: %4.1f s | PIR: %d | REL: %-3s | Pozostalo: %4.1f s\n",
                  mv, holdTimeMs / 1000.0f, motion, relayActive ? "ON" : "OFF",
                  remainingMs / 1000.0f);
  }
}