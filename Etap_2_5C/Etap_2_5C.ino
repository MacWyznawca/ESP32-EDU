/*
 * ETAP 5C: Odczyt BMP280 i wyswietlanie na OLED 0,96" na jednej magistrali I2C
 * Wymagane biblioteki (dokladne nazwy w Menedzerze Bibliotek):
 *   - "Adafruit BMP280 Library" (by Adafruit) [+ zaleznośi: Adafruit Unified Sensor, Adafruit BusIO]
 *   - "Adafruit SSD1306" (by Adafruit) [+ zalezność: Adafruit GFX Library]
 *   - "DHT sensor library" (autor: Adafruit) [+ zalezność Adafruit]
 *   Moduł DHT S - PIN 23, środkowy - 3V3, (-) - GND
 */

#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>

constexpr uint8_t PIN_SDA = 21;
constexpr uint8_t PIN_SCL = 22;
constexpr uint8_t DHT_PIN = 23;

constexpr uint8_t OLED_WIDTH  = 128;
constexpr uint8_t OLED_HEIGHT = 64;
constexpr uint8_t OLED_ADDR   = 0x3C;

Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
Adafruit_BMP280 bmp;
DHT dht(DHT_PIN, DHT11);

bool bmpOk = false;
uint32_t lastUpdateMs = 0;

void setup() {
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    Serial.println("BLAD: Nie wykryto OLED pod 0x3C!");
  } else {
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("ESP32 + I2C Init...");
    display.display();
  }

  // Proba obu popularnych adresow BMP280 (0x76 i 0x77)
  bmpOk = bmp.begin(0x76) || bmp.begin(0x77);
  if (!bmpOk) {
    Serial.println("BLAD: Nie wykryto BMP280 (0x76/0x77)! Sprawdz SDO i CSB.");
  } else {
    bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,
                    Adafruit_BMP280::SAMPLING_X2,
                    Adafruit_BMP280::SAMPLING_X16,
                    Adafruit_BMP280::FILTER_X16,
                    Adafruit_BMP280::STANDBY_MS_500);
  }
  dht.begin();
}

void loop() {
  if (millis() - lastUpdateMs < 1000) return;
  lastUpdateMs = millis();

  if (!bmpOk) return;

  float tempC = bmp.readTemperature();
  float pressHpa = bmp.readPressure() / 100.0f;
  float humOut = dht.readHumidity();

  Serial.printf("BMP280 -> T: %.2f C | P: %.2f hPa | H: %.0f%%\n", tempC, pressHpa, humOut);

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("STACJA BMP280 (I2C)");
  display.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  display.setTextSize(2);
  display.setCursor(0, 18);
  display.printf("%.1f C", tempC);

  display.setTextSize(1);
  display.setCursor(0, 42);
  display.printf("%.1f hPa", pressHpa);
  display.setCursor(0, 54);
  display.printf("%.1f%%", humOut);
  display.display();
}