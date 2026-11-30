/*
 * ETAP 0: Weryfikacja środowiska Arduino-ESP32 (Espressif v3.x)
 * Wymagane biblioteki zewnętrzne: BRAK (wszystko w rdzeniu esp32 by Espressif Systems)
 * Podłączenie: sama płytka ESP32 przez USB (używamy wbudowanej LED na GPIO 2)
 */

constexpr uint8_t PIN_LED_BUILTIN = 2;

void setup() {
  Serial.begin(115200);
  delay(1000); // czas na otwarcie Serial Monitora

  pinMode(PIN_LED_BUILTIN, OUTPUT);

  Serial.println("\n=== DIAGNOSTYKA ESP32 ===");
  Serial.printf("Model ukladu:   %s (rev %d)\n", ESP.getChipModel(), ESP.getChipRevision());
  Serial.printf("Rdzenie / CPU:  %d @ %u MHz\n", ESP.getChipCores(), ESP.getCpuFreqMHz());
  Serial.printf("Flash / Heap:   %u MB / %u B wolnego RAM\n",
                ESP.getFlashChipSize() / (1024 * 1024), ESP.getFreeHeap());
  Serial.printf("Arduino Core:   %s (IDF: %s)\n", ESP_ARDUINO_VERSION_STR, esp_get_idf_version());
  Serial.printf("Loop dziala na rdzeniu nr: %d\n", xPortGetCoreID());
}

void loop() {
  static bool ledState = false;
  ledState = !ledState;
  digitalWrite(PIN_LED_BUILTIN, ledState);
  Serial.printf("[%lu ms] LED = %s\n", millis(), ledState ? "ON" : "OFF");
  delay(1000); // jedyny i ostatni raz używamy delay() w pętli głównej :)
}