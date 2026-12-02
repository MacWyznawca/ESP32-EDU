/*
 * =========================================================================
 * Węzeł kliencki ESP-NOW (ESP32 DevKit) - Arduino IDE + Espressif Core 3.x
 * =========================================================================
 * WYMAGANE BIBLIOTEKI (w Library Manager):
 *
 * 1. Dla SENSOR_SIMULATION:
 *    - Brak zewnętrznych bibliotek (wszystko w rdzeniu Espressif ESP32).
 *
 * 2. Gdy wybrano SENSOR_DS18B20:
 *    - "OneWire" (autor: Jim Studt / Paul Stoffregen)
 *    - "DallasTemperature" (autor: Miles Burton)
 *
 * 3. Gdy wybrano SENSOR_DHT11:
 *    - "DHT sensor library" (autor: Adafruit)
 *    - "Adafruit Unified Sensor" (autor: Adafruit)
 * =========================================================================
 */

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>

// ================= KONFIGURACJA STANOWISKA =================
#define GROUP_ID        1       // Musi się zgadzać z GROUP_ID bramki
#define USE_ENCRYPTION  0       // Musi się zgadzać z USE_ENCRYPTION bramki

// Klucze 16-bajtowe (używane tylko gdy USE_ENCRYPTION == 1)
static const uint8_t PMK_KEY[16] = { 'T','I','R','_','P','M','K','_','2','0','2','6','_','0','0','1' };
static const uint8_t LMK_KEY[16] = { 'T','I','R','_','L','M','K','_','2','0','2','6','_','0','0','1' };

// Wybór źródła danych pomiarowych:
#define SENSOR_SIMULATION 0
#define SENSOR_DS18B20    1
#define SENSOR_DHT11      2

#define SENSOR_TYPE       SENSOR_SIMULATION  // <-- Zmień na wybrany wariant

// Przypisanie pinów
#define LED_PIN           2     // Wbudowana LED
#define BUTTON_PIN        0     // Wbudowany przycisk BOOT (aktywny stanem LOW)

#define PUBLISH_INTERVAL_MS 3000UL
#define MAX_TX_FAILS        5   // Po 5 nieudanych transmisjach szukaj bramki na nowo
// ===========================================================

#if SENSOR_TYPE == SENSOR_DS18B20
  #define SENSOR_PIN        4    // Pin danych dla DS18B20
  #include <OneWire.h>
  #include <DallasTemperature.h>
  OneWire oneWire(SENSOR_PIN);
  DallasTemperature sensors(&oneWire);
#elif SENSOR_TYPE == SENSOR_DHT11
  #define SENSOR_PIN        23    // Pin danych dla DS18B20 lub DHT11
  #include <DHT.h>
  DHT dht(SENSOR_PIN, DHT11);
#endif

// ================= WSPÓLNY PROTOKÓŁ ESP-NOW =================
#define PROTO_MAGIC 0x494F

enum PacketType : uint8_t {
  PKT_DISCOVER      = 1,
  PKT_DISCOVER_ACK  = 2,
  PKT_TELEMETRY     = 3,
  PKT_CMD_LED       = 4,
  PKT_GATEWAY_RESET = 5
};

typedef struct __attribute__((packed)) {
  uint16_t magic;
  uint8_t  groupId;
  uint8_t  type;
  uint8_t  seq;
  uint8_t  targetMac[6];
  int16_t  tempX100;
  int16_t  humX10;
  uint8_t  btnState;
  uint8_t  ledState;
  uint8_t  channel;
} EspNowPacket;
// ============================================================

typedef struct {
  uint8_t      srcMac[6];
  EspNowPacket pkt;
} RxItem;

static const uint8_t BROADCAST_MAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

QueueHandle_t rxQueue = nullptr;
uint8_t myMac[6];
uint8_t gatewayMac[6];

bool paired = false;
uint8_t currentChannel = 1;
uint8_t txSeq = 0;
volatile uint8_t txFailCount = 0;

bool ledState = false;
bool stableBtnState = HIGH;
unsigned long lastPublishMs = 0;
unsigned long lastDiscoverMs = 0;

// Zgodność z ESP-IDF 5.1-5.4 (Core 3.0-3.2) oraz ESP-IDF 5.5+ (Core 3.3+)
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 5, 0)
void onDataSent(const esp_now_send_info_t *tx_info, esp_now_send_status_t status) {
#else
void onDataSent(const uint8_t *mac_addr, esp_now_send_status_t status) {
#endif
  if (!paired) return; // Nie zliczamy błędów dla broadcastów discovery
  if (status == ESP_NOW_SEND_SUCCESS) {
    txFailCount = 0;
  } else if (txFailCount < 255) {
    txFailCount = txFailCount + 1;
  }
}

void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(EspNowPacket) || rxQueue == nullptr) return;

  RxItem item;
  memcpy(item.srcMac, info->src_addr, 6);
  memcpy(&item.pkt, data, sizeof(EspNowPacket));

  if (item.pkt.magic != PROTO_MAGIC || item.pkt.groupId != GROUP_ID) return;
  xQueueSend(rxQueue, &item, 0);
}

bool registerPeer(const uint8_t *mac, bool encrypted) {
  if (esp_now_is_peer_exist(mac)) {
    esp_now_del_peer(mac);
  }
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0; // 0 = aktualny kanał radia
  peer.ifidx   = WIFI_IF_STA;
  peer.encrypt = encrypted;
  if (encrypted) {
    memcpy(peer.lmk, LMK_KEY, 16);
  }
  return (esp_now_add_peer(&peer) == ESP_OK);
}

void unpairGateway(const char* reason) {
  if (paired) {
    esp_now_del_peer(gatewayMac);
    paired = false;
  }
  txFailCount = 0;
  Serial.printf("[LINK] Rozparowano (%s) - szukam bramki na kanałach 1..13...\n", reason);
}

bool readSensor(int16_t &tempX100, int16_t &humX10) {
  humX10 = -1;

#if SENSOR_TYPE == SENSOR_DS18B20
  sensors.requestTemperatures();
  float t = sensors.getTempCByIndex(0);
  if (t == DEVICE_DISCONNECTED_C) {
    tempX100 = -9999;
    return false;
  }
  tempX100 = (int16_t)lroundf(t * 100.0f);
  return true;

#elif SENSOR_TYPE == SENSOR_DHT11
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (isnan(t) || isnan(h)) {
    tempX100 = -9999;
    return false;
  }
  tempX100 = (int16_t)lroundf(t * 100.0f);
  humX10   = (int16_t)lroundf(h * 10.0f);
  return true;

#else
  float t = 22.0f + ((millis() / 1000) % 30) * 0.1f;
  tempX100 = (int16_t)lroundf(t * 100.0f);
  return true;
#endif
}

void sendTelemetry(const char* tag) {
  if (!paired) return;

  EspNowPacket pkt = {};
  pkt.magic    = PROTO_MAGIC;
  pkt.groupId  = GROUP_ID;
  pkt.type     = PKT_TELEMETRY;
  pkt.seq      = txSeq++;
  pkt.btnState = (stableBtnState == LOW) ? 1 : 0;
  pkt.ledState = ledState ? 1 : 0;

  // Odczyt do zwykłych, wyrównanych zmiennych na stosie
  int16_t t = -9999;
  int16_t h = -1;
  readSensor(t, h);

  // Przepisanie wartości do spakowanej struktury
  pkt.tempX100 = t;
  pkt.humX10   = h;

  Serial.printf("[TX%s] T=%.2f *C | BTN=%s | LED=%s\n",
                tag, t / 100.0f,
                pkt.btnState ? "PRESSED" : "RELEASED",
                pkt.ledState ? "ON" : "OFF");
  Serial.flush(); // Opróżnienie UART przed impulsem TX radia

  esp_now_send(gatewayMac, (uint8_t*)&pkt, sizeof(pkt));
}

void processRxQueue() {
  RxItem item;
  while (xQueueReceive(rxQueue, &item, 0) == pdTRUE) {
    switch (item.pkt.type) {
      case PKT_DISCOVER_ACK:
        // Sprawdź czy odpowiedź broadcast jest zaadresowana dokładnie do nas
        if (memcmp(item.pkt.targetMac, myMac, 6) == 0) {
          memcpy(gatewayMac, item.srcMac, 6);
          currentChannel = item.pkt.channel;
          esp_wifi_set_channel(currentChannel, WIFI_SECOND_CHAN_NONE);

          if (registerPeer(gatewayMac, USE_ENCRYPTION == 1)) {
            paired = true;
            txFailCount = 0;
            Serial.printf("[LINK] Sparowano z bramką na kanale %d (MAC: %02X:%02X:%02X:%02X:%02X:%02X)\n",
                          currentChannel,
                          gatewayMac[0], gatewayMac[1], gatewayMac[2],
                          gatewayMac[3], gatewayMac[4], gatewayMac[5]);
            sendTelemetry(" INIT");
            lastPublishMs = millis();
          }
        }
        break;

      case PKT_CMD_LED:
        ledState = (item.pkt.ledState != 0);
        digitalWrite(LED_PIN, ledState ? HIGH : LOW);
        Serial.printf("[RX] Komenda LED => %s\n", ledState ? "ON" : "OFF");
        sendTelemetry(" ACK"); // Natychmiastowe potwierdzenie nowego stanu LED na WWW
        break;

      case PKT_GATEWAY_RESET:
        if (paired) {
          unpairGateway("restart bramki");
        }
        break;

      default:
        break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(LED_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  digitalWrite(LED_PIN, LOW);

#if SENSOR_TYPE == SENSOR_DS18B20
  sensors.begin();
  sensors.setResolution(9); // ~94 ms zamiast 750 ms blokady pętli
#elif SENSOR_TYPE == SENSOR_DHT11
  dht.begin();
#endif

  // KRYTYCZNE: wyłącz zapamiętane w NVS stare sieci Wi-Fi, żeby nie przestawiały kanału
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, true);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_11dBm);

  esp_wifi_get_mac(WIFI_IF_STA, myMac);
  Serial.printf("Węzeł node_%02X%02X start (Grupa %d, szyfrowanie: %s)\n",
                myMac[4], myMac[5], GROUP_ID, USE_ENCRYPTION ? "TAK" : "NIE");

  rxQueue = xQueueCreate(8, sizeof(RxItem));

  if (esp_now_init() != ESP_OK) {
    Serial.println("BŁĄD: esp_now_init()");
    while (1) delay(1000);
  }

#if USE_ENCRYPTION == 1
  esp_now_set_pmk(PMK_KEY);
#endif

  esp_now_register_send_cb(onDataSent);
  esp_now_register_recv_cb(onDataRecv);
  registerPeer(BROADCAST_MAC, false);
}

void loop() {
  unsigned long now = millis();

  // 1. Odbiór ramek z kolejki FreeRTOS
  processRxQueue();

  // 2. Utrata łącza (np. zmiana kanału bramki lub wyłączenie zasilania bramki)
  if (paired && txFailCount >= MAX_TX_FAILS) {
    unpairGateway("utrata ACK warstwy MAC");
  }

  // 3. Channel Hopping 1..13 gdy brak parowania
  if (!paired) {
    if (now - lastDiscoverMs >= 100) {
      lastDiscoverMs = now;
      currentChannel = (currentChannel % 13) + 1;
      esp_wifi_set_channel(currentChannel, WIFI_SECOND_CHAN_NONE);

      EspNowPacket pkt = {};
      pkt.magic   = PROTO_MAGIC;
      pkt.groupId = GROUP_ID;
      pkt.type    = PKT_DISCOVER;
      pkt.seq     = txSeq++;
      esp_now_send(BROADCAST_MAC, (uint8_t*)&pkt, sizeof(pkt));
    }
    delay(2);
    return;
  }

  // 4. Nieblokujący debouncing obu zboczy przycisku BOOT (GPIO0)
  static bool lastRawBtn = HIGH;
  static unsigned long lastBtnDebounceMs = 0;

  bool rawBtn = digitalRead(BUTTON_PIN);
  if (rawBtn != lastRawBtn) {
    lastBtnDebounceMs = now;
    lastRawBtn = rawBtn;
  }

  if ((now - lastBtnDebounceMs) > 50 && rawBtn != stableBtnState) {
    stableBtnState = rawBtn;
    sendTelemetry(" BTN");
  }

  // 5. Okresowe wysyłanie telemetrii
  if (now - lastPublishMs >= PUBLISH_INTERVAL_MS) {
    lastPublishMs = now;
    sendTelemetry("");
  }

  delay(2);
}