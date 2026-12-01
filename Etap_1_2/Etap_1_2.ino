/*
 * ETAP 2: ADC1 (Potencjometr 10k) + Czujnik ruchu PIR HC-SR501
 * Wymagane biblioteki zewnętrzne: BRAK
 * Podłączenie:
 *   - Potencjometr B10K: skrajne -> 3V3 i GND, srodkowy -> GPIO 34 (ADC1)
 *   - PIR HC-SR501: VCC -> VIN (5V!), GND -> GND, OUT -> GPIO 35 (logika 3.3V)
 *     (potencjometry na PIR skrecic w lewo na min. czas)
 */

constexpr uint8_t PIN_POT    = 34; // ADC1_CH6 (input-only, bezpieczny z Wi-Fi)
constexpr uint8_t PIN_PIR    = 35; // input-only
constexpr uint8_t PIN_RELAY1 = 19;

constexpr uint8_t RELAY_ON   = LOW;
constexpr uint8_t RELAY_OFF  = HIGH;

constexpr uint32_t PRINT_INTERVAL_MS = 300;
uint32_t lastPrintMs = 0;

// Proste usrednianie niwelujace szum ADC w ESP32
uint32_t readAdcAveragedMv(uint8_t pin, uint8_t samples = 16) {
  uint32_t sum = 0;
  for (uint8_t i = 0; i < samples; i++) {
    sum += analogReadMilliVolts(pin); // korzysta z fabrycznej kalibracji eFuse
  }
  return sum / samples;
}

void setup() {
  Serial.begin(115200);

  analogReadResolution(12); // 0..4095
  analogSetPinAttenuation(PIN_POT, ADC_11db); // zakres pomiarowy do ~3.1V

  pinMode(PIN_PIR, INPUT); // GPIO 35 nie ma wewnetrznego pull-up!

  pinMode(PIN_RELAY1, OUTPUT);
  digitalWrite(PIN_RELAY1, RELAY_OFF);

  Serial.println("Etap 2 gotowy. Otworz Narzedzia -> Serial Plotter.");
}

void loop() {
  // Natychmiastowa reakcja na PIR
  static bool lastMotion = false;
  bool motion = digitalRead(PIN_PIR);

  if (motion != lastMotion) {
    lastMotion = motion;
    digitalWrite(PIN_RELAY1, motion ? RELAY_ON : RELAY_OFF);
    Serial.printf("PIR_EVENT: %s\n", motion ? "WYKRYTO_RUCH" : "BRAK_RUCHU");
  }

  // Okresowy odczyt ADC (format przyjazny dla Serial Plottera)
  if (millis() - lastPrintMs >= PRINT_INTERVAL_MS) {
    lastPrintMs = millis();

    int rawVal = analogRead(PIN_POT);
    uint32_t mv = readAdcAveragedMv(PIN_POT, 16);

    Serial.printf("RAW:%d,mV:%lu,PIR:%d\n", rawVal, mv, motion ? 1000 : 0);
  }
}