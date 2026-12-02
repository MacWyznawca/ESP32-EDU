/*
 * ETAP 5A: Skaner I2C (diagnostyka polaczen przed wgraniem bibliotek czujnikow)
 * Wymagane biblioteki zewnętrzne: BRAK (Wire jest w rdzeniu ESP32)
 * Podłączenie (rownolegle do GPIO 21/22):
 *   - OLED 0.96":    GND->GND, VCC->3V3, SCL->GPIO 22, SDA->GPIO 21  (UWAGA NA KOLEJNOSC PINOW!)
 *   - GY-BMP280-3.3: VCC->3V3, GND->GND, SCL->GPIO 22, SDA->GPIO 21, SDO->GND (adres 0x76), CSB->3V3
 */

#include <Wire.h>

constexpr uint8_t PIN_SDA = 21;
constexpr uint8_t PIN_SCL = 22;

void setup() {
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(100000); // 100 kHz - bezpieczne dla przewodow DuPont
  Serial.println("\nStart skanera I2C (SDA=21, SCL=22)...");

  // Odczyt aktualnie ustawionej wartości
  Serial.print("Aktualny zegar I2C: ");
  Serial.print(Wire.getClock());
  Serial.println(" Hz");
}

void loop() {
  uint8_t found = 0;
  Serial.println("Skanowanie adresow 0x01..0x7E:");

  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    uint8_t err = Wire.endTransmission();

    if (err == 0) {
      Serial.printf("  -> Znaleziono urzadzenie pod adresem: 0x%02X", addr);
      if (addr == 0x3C || addr == 0x3D) Serial.print(" (prawdopodobnie OLED SSD1306)");
      if (addr == 0x76 || addr == 0x77) Serial.print(" (prawdopodobnie BMP280/BME280)");
      Serial.println();
      found++;
    }
  }

  if (found == 0) {
    Serial.println("  BRAK URZADZEN! Sprawdz zasilanie 3.3V oraz czy SDA/SCL nie sa zamienione.");
  }
  Serial.println("---");
  delay(3000);
}