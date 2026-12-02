/*
 * ETAP 3: Sprzetowy PWM w Arduino-ESP32 v3.x (LEDC) - LED RGB + Buzzer pasywny
 * Wymagane biblioteki zewnętrzne: BRAK
 * Podłączenie:
 *   - LED RGB: R -> 220 Ohm -> GPIO 25, G -> 220 Ohm -> GPIO 26, B -> 220 Ohm -> GPIO 27,
 *     najdluzsza noga (wspolna katoda) -> GND
 *   - Buzzer pasywny: (+) -> GPIO 33 (ew. przez 220 Ohm), (-) -> GND
 *   - Potencjometr: nadal na GPIO 34
 */
//Piny LED RGB, gdy najdłuszy jest trzeci od lewej (drugi od prawej):
constexpr uint8_t PIN_LED_R  = 25; // 4 od lewej
constexpr uint8_t PIN_LED_G  = 26; // 2 od lewej
constexpr uint8_t PIN_LED_B  = 27; // 1 od lewej
constexpr uint8_t PIN_BUZZER = 33; // do Llusa
constexpr uint8_t PIN_POT    = 34; // Do środkowego w potencjometrze

// Zmien na true, jesli w zestawie trafila sie dioda ze wspolna ANODA (najdluzsza noga do 3V3)
// W zestawie wspolna KATODA (najdluzsza noga do GND)
constexpr bool RGB_COMMON_ANODE = false;

constexpr uint32_t PWM_FREQ_HZ = 5000;
constexpr uint8_t  PWM_RES_BIT = 8; // da zakres 0..255

void setRgb(uint8_t r, uint8_t g, uint8_t b) {
  if (RGB_COMMON_ANODE) {
    r = 255 - r; g = 255 - g; b = 255 - b;
  }
  ledcWrite(PIN_LED_R, r);
  ledcWrite(PIN_LED_G, g);
  ledcWrite(PIN_LED_B, b);
}

void setup() {
  Serial.begin(115200);

  // NOWE API w rdzeniu Espressif v3.x (ledcSetup / ledcAttachPin juz nie istnieja!)
  ledcAttach(PIN_LED_R, PWM_FREQ_HZ, PWM_RES_BIT);
  ledcAttach(PIN_LED_G, PWM_FREQ_HZ, PWM_RES_BIT);
  ledcAttach(PIN_LED_B, PWM_FREQ_HZ, PWM_RES_BIT);
  ledcAttach(PIN_BUZZER, 2000, PWM_RES_BIT);

  ledcWriteTone(PIN_BUZZER, 0); // cisza na start
  Serial.println("Etap 3 gotowy. Krec potencjometrem (zielony -> zolty -> czerwony + alarm).");
}

void loop() {
  static uint32_t lastUpdateMs = 0;
  if (millis() - lastUpdateMs < 50) return;
  lastUpdateMs = millis();

  uint32_t mv = analogReadMilliVolts(PIN_POT);
  uint8_t level = constrain(map(mv, 0, 3100, 0, 255), 0, 255);

  // Plynne przejscie z zielonego (0) przez zolty (128) do czerwonego (255)
  uint8_t red   = level;
  uint8_t green = 255 - level;
  setRgb(red, green, 0);

  // Powyzej 85% skali uruchamiamy przerywany sygnal alarmowy na buzzerze pasywnym
  if (level > 220) {
    bool beepPhase = (millis() / 250) % 2 == 0;
    ledcWriteTone(PIN_BUZZER, beepPhase ? 2300 : 0);
  } else {
    ledcWriteTone(PIN_BUZZER, 0);
  }
}