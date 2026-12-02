/*
 * =========================================================================
 * Węzeł kliencki MQTT (ESP32 DevKit) - Arduino IDE + Espressif ESP32 Core 3.x
 * =========================================================================
 * WYMAGANE BIBLIOTEKI (do zainstalowania w Library Manager):
 *
 * 1. Zawsze wymagana:
 *    - "PubSubClient" (autor: Nick O'Leary)
 *
 * 2. Gdy wybrano SENSOR_DS18B20:
 *    - "OneWire" (autor: Jim Studt / Paul Stoffregen)
 *    - "DallasTemperature" (autor: Miles Burton)
 *
 * 3. Gdy wybrano SENSOR_DHT11:
 *    - "DHT sensor library" (autor: Adafruit)
 *    - "Adafruit Unified Sensor" (autor: Adafruit - wymagana zależność)
 * =========================================================================
 */

#include <WiFi.h>
#include <PubSubClient.h>

// ================= KONFIGURACJA STANOWISKA =================
// 0 = Wariant A (łączenie do ESP32 Brokera przez SoftAP grupy)
// 1 = Wariant B (łączenie do centralnego brokera Mosquitto na MacBooku)
#define USE_EXTERNAL_BROKER 0

#if USE_EXTERNAL_BROKER == 0
  #define GROUP_ID 1 // Zmienić dla kadej z grup na inny numer np.: 2, 3, 4
  const String WIFI_SSID = "IIoT_Grupa_" + String(GROUP_ID); // Nie ruszać! Generowanie automagicznie
  const char*  WIFI_PASS = "12345678"; // Nie ruszać!
  const char*  MQTT_HOST = "192.168.4.1";   // Domyślne IP SoftAP ESP32
#else
  const String WIFI_SSID = "Siec_Lab_WiFi";
  const char*  WIFI_PASS = "haslo_wifi";
  const char*  MQTT_HOST = "192.168.1.50";  // IP MacBooka z Mosquitto - zapytać prowadzącego
#endif

// Wybór źródła danych pomiarowych:
#define SENSOR_SIMULATION 0
#define SENSOR_DS18B20    1
#define SENSOR_DHT11      2

#define SENSOR_TYPE       SENSOR_SIMULATION      // <-- Zmień na wybrany wariant

// Przypisanie pinów
#define LED_PIN           2   // Wbudowana niebieska LED na większości DevKit (lub zewnętrzna)
#define BUTTON_PIN        0   // Wbudowany przycisk BOOT na GPIO0 (aktywny stanem LOW)
#define SENSOR_PIN        4  // Wspólny pin danych dla DS18B20 lub DHT11
// ===========================================================

#if SENSOR_TYPE == SENSOR_DS18B20
  #include <OneWire.h>
  #include <DallasTemperature.h>
  OneWire oneWire(SENSOR_PIN);
  DallasTemperature sensors(&oneWire);
#elif SENSOR_TYPE == SENSOR_DHT11
  #include <DHT.h>
  DHT dht(SENSOR_PIN, DHT11);
#endif

WiFiClient espClient;
PubSubClient mqtt(espClient);

String nodeId;
String topicTemp;
String topicHum;
String topicStatus;
String topicLed;

unsigned long lastPublishMs = 0;
const unsigned long PUBLISH_INTERVAL_MS = 2500; // >= 2000 ms wymagane dla DHT11

// Zmienne do nieblokującego debouncingu przycisku BOOT
bool lastButtonState = HIGH;
unsigned long lastDebounceMs = 0;

// Obsługa przychodzących wiadomości MQTT (komendy sterujące)
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String msg;
  msg.reserve(length);
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }

  Serial.printf("[RX] %s => %s\n", topic, msg.c_str());

  if (msg == "ON" || msg == "1") {
    digitalWrite(LED_PIN, HIGH);
  } else if (msg == "OFF" || msg == "0") {
    digitalWrite(LED_PIN, LOW);
  }
}

// Odczyt temperatury (oraz opcjonalnie wilgotności dla DHT11)
bool readSensor(float &tempOut, float &humOut, bool &hasHumidity) {
  hasHumidity = false;

#if SENSOR_TYPE == SENSOR_DS18B20
  sensors.requestTemperatures();
  tempOut = sensors.getTempCByIndex(0);
  if (tempOut == DEVICE_DISCONNECTED_C) {
    Serial.println("[BŁĄD] Brak odpowiedzi DS18B20 - sprawdź pin i rezystor pull-up 4.7k!");
    return false;
  }
  return true;

#elif SENSOR_TYPE == SENSOR_DHT11
  // Biblioteka Adafruit automatycznie buforuje pomiar przez 2 s (bezpieczne przy klikaniu BOOT)
  tempOut = dht.readTemperature();
  humOut  = dht.readHumidity();
  if (isnan(tempOut) || isnan(humOut)) {
    Serial.println("[BŁĄD] Nieudany odczyt DHT11 - sprawdź okablowanie!");
    return false;
  }
  hasHumidity = true;
  return true;

#else
  // Symulacja temperatury (22.0 - 25.0°C) do testów bez podłączonego czujnika
  tempOut = 22.0 + ((millis() / 1000) % 30) * 0.1;
  return true;
#endif
}

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID.c_str(), WIFI_PASS);
  Serial.printf("Łączenie z WiFi: %s", WIFI_SSID.c_str());
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.printf("\nPołączono! IP: %s\n", WiFi.localIP().toString().c_str());
}

void connectMQTT() {
  while (!mqtt.connected()) {
    Serial.printf("Łączenie z brokerem %s jako %s... ", MQTT_HOST, nodeId.c_str());

    // Konfiguracja LWT (Last Will and Testament)
    bool ok = mqtt.connect(
      nodeId.c_str(),
      nullptr, nullptr,
      topicStatus.c_str(),
      0,
      true,
      "OFFLINE"
    );

    if (ok) {
      Serial.println("OK!");
      mqtt.publish(topicStatus.c_str(), "ONLINE", true);
      mqtt.subscribe(topicLed.c_str());
      mqtt.subscribe("iiot/all/led");
    } else {
      Serial.printf("Błąd (rc=%d), ponowna próba za 2s\n", mqtt.state());
      delay(2000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP); // GPIO0 ma zwykle zewnętrzny pull-up, INPUT_PULLUP nie zaszkodzi
  digitalWrite(LED_PIN, LOW);

#if SENSOR_TYPE == SENSOR_DS18B20
  sensors.begin();
#elif SENSOR_TYPE == SENSOR_DHT11
  dht.begin();
#endif

  // Unikalne ID na podstawie fabrycznego MAC (brak kolizji ClientID w grupie)
  uint16_t macSuffix = (uint16_t)(ESP.getEfuseMac() >> 32);
  char idBuf[16];
  snprintf(idBuf, sizeof(idBuf), "node_%04X", macSuffix);

  nodeId      = String(idBuf);
  topicTemp   = "iiot/" + nodeId + "/temp";
  topicHum    = "iiot/" + nodeId + "/hum";
  topicStatus = "iiot/" + nodeId + "/status";
  topicLed    = "iiot/" + nodeId + "/led";

  connectWiFi();
  mqtt.setServer(MQTT_HOST, 1883);
  mqtt.setCallback(mqttCallback);
  mqtt.setKeepAlive(10); // Krótki Keep-Alive -> szybka detekcja LWT na zajęciach
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  if (!mqtt.connected()) connectMQTT();
  mqtt.loop();

  unsigned long now = millis();

  // Nieblokujące wykrycie wciśnięcia przycisku BOOT (zbocze opadające HIGH -> LOW)
  bool currentButtonState = digitalRead(BUTTON_PIN);
  bool manualTrigger = false;
  if (lastButtonState == HIGH && currentButtonState == LOW && (now - lastDebounceMs > 250)) {
    manualTrigger = true;
    lastDebounceMs = now;
  }
  lastButtonState = currentButtonState;

  // Wysyłanie cykliczne (proaktywne) lub po naciśnięciu BOOT (reaktywne)
  if (now - lastPublishMs >= PUBLISH_INTERVAL_MS || manualTrigger) {
    lastPublishMs = now;

    float temp = 0.0f;
    float hum  = 0.0f;
    bool hasHumidity = false;

    if (readSensor(temp, hum, hasHumidity)) {
      char payload[16];
      snprintf(payload, sizeof(payload), "%.2f", temp);
      mqtt.publish(topicTemp.c_str(), payload);
      Serial.flush();
      Serial.printf("[TX] %s => %s°C%s\n",
                    topicTemp.c_str(), payload, manualTrigger ? " (BOOT)" : "");

      if (hasHumidity) {
        snprintf(payload, sizeof(payload), "%.1f", hum);
        mqtt.publish(topicHum.c_str(), payload);
        Serial.flush();
        Serial.printf("[TX] %s => %s %%\n", topicHum.c_str(), payload);
      }
    }
  }
}