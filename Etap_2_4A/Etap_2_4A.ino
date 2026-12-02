/*
 * ETAP 4: DS18B20 na magistrali 1-Wire (odczyt asynchroniczny bez blokowania 750 ms)
 * Wymagane biblioteki (dokladne nazwy w Menedzerze Bibliotek):
 *   - "OneWire" (by Jim Studt / Paul Stoffregen)
 *   - "DallasTemperature" (by Miles Burton)
 * Podłączenie (TO-92 plaska strona do siebie, od lewej: GND, DQ, VDD):
 *   - Pin 1 -> GND, Pin 2 -> GPIO 4, Pin 3 -> 3V3
 *   - Rezystor 4.7 kOhm miedzy GPIO 4 a 3V3 (OBOWIAZKOWY!)
 */

#include <OneWire.h>
#include <DallasTemperature.h>

constexpr uint8_t PIN_ONEWIRE = 4;
constexpr uint32_t CONV_TIME_MS = 750; // czas konwersji dla 12 bitow
constexpr uint32_t READ_PERIOD_MS = 2000;

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature ds18b20(&oneWire);

bool conversionInProgress = false;
uint32_t convStartMs = 0;
uint32_t lastCycleMs = 0;

void printRomAddress(DeviceAddress addr) {
  for (uint8_t i = 0; i < 8; i++) {
    if (addr[i] < 16) Serial.print("0");
    Serial.print(addr[i], HEX);
  }
}

void setup() {
  Serial.begin(115200);
  ds18b20.begin();
  ds18b20.setResolution(12);
  ds18b20.setWaitForConversion(false); // KLUCZOWE: requestTemperatures() wraca natychmiast!

  int count = ds18b20.getDeviceCount();
  Serial.printf("Znaleziono czujnikow DS18B20: %d\n", count);

  DeviceAddress addr;
  if (ds18b20.getAddress(addr, 0)) {
    Serial.print("Adres ROM [0]: ");
    printRomAddress(addr);
    Serial.println();
  }
}

void loop() {
  uint32_t now = millis();

  // Krok 1: Zlecamy pomiar
  if (!conversionInProgress && (now - lastCycleMs >= READ_PERIOD_MS)) {
    uint32_t t0 = micros();
    ds18b20.requestTemperatures();
    uint32_t dt = micros() - t0;

    conversionInProgress = true;
    convStartMs = now;
    lastCycleMs = now;
    Serial.printf("[%lu ms] Zlecono konwersje (zajelo tylko %lu us)\n", now, dt);
  }

  // Krok 2: Po 750 ms odbieramy gotowy wynik
  if (conversionInProgress && (now - convStartMs >= CONV_TIME_MS)) {
    conversionInProgress = false;
    float tempC = ds18b20.getTempCByIndex(0);
    float tempC2 = ds18b20.getTempCByIndex(1);

    if (tempC == DEVICE_DISCONNECTED_C) {
      Serial.println("BLAD: Czujnik DS18B20-1 odlaczony lub brak rezystora 4.7k!");
    } else {
      Serial.printf("[%lu ms] Temperatura DS18B20-1: %.2f C\n", now, tempC);
    }
    if (tempC2 == DEVICE_DISCONNECTED_C) {
      Serial.println("BLAD: Czujnik DS18B20-2 odlaczony lub brak rezystora 4.7k!");
    } else {
      Serial.printf("[%lu ms] Temperatura DS18B20-2: %.2f C\n", now, tempC2);
    }
  }

  // W miedzyczasie petla loop() kreci sie z pelna predkoscia (np. obsluguje przyciski/Wi-Fi)
}