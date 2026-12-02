/*
 * =========================================================================
 * Bramka Edge ESP-NOW + Serwer WWW (ESP32 Core 3.x / Espressif)
 * Brak zewnętrznych bibliotek - wyłącznie wbudowane API Espressif.
 * =========================================================================
 */

#include <WiFi.h>
#include <WebServer.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>

// ================= KONFIGURACJA GRUPY =================
#define GROUP_ID        1       // Unikalny numer grupy (1, 2, 3...)
#define USE_ENCRYPTION  0       // 0 = brak szyfrowania (do 8 nodów), 1 = CCMP (max 5-6 nodów w AP_STA)

#if USE_ENCRYPTION == 1
  #define MAX_NODES     6
#else
  #define MAX_NODES     10
#endif

// Opcjonalna sieć lokalna (zostaw "" aby działać w czystym trybie SoftAP)
const char* STA_SSID = "WaszaSiećWiFi";
const char* STA_PASS = "HasłoWaszejSieciWiFi";
// Jak nie podasz własnej sieci WiFi, to ESP utworzy swojego SoftAP i własną sięc z danymi jak nizej
const String AP_SSID = "IIoT_Grupa_" + String(GROUP_ID);
const char*  AP_PASS = "12345678";

// Klucze 16-bajtowe (używane tylko gdy USE_ENCRYPTION == 1; identyczne w Gateway i Node)
static const uint8_t PMK_KEY[16] = { 'T','I','R','_','P','M','K','_','2','0','2','6','_','0','0','1' };
static const uint8_t LMK_KEY[16] = { 'T','I','R','_','L','M','K','_','2','0','2','6','_','0','0','1' };

#define NODE_TIMEOUT_MS 10000UL // Po 10 s ciszy węzeł przechodzi na OFFLINE (zastępuje LWT)
// ======================================================

// ================= WSPÓLNY PROTOKÓŁ ESP-NOW =================
#define PROTO_MAGIC 0x494F

enum PacketType : uint8_t {
  PKT_DISCOVER      = 1, // Node -> Broadcast: szukam bramki
  PKT_DISCOVER_ACK  = 2, // Gateway -> Broadcast (z targetMac): potwierdzenie i kanał
  PKT_TELEMETRY     = 3, // Node -> Gateway: pomiary + stan przycisku i LED
  PKT_CMD_LED       = 4, // Gateway -> Node: sterowanie LED
  PKT_GATEWAY_RESET = 5  // Gateway -> Broadcast: bramka wystartowała, paruj ponownie
};

typedef struct __attribute__((packed)) { // Oznacza, ze w strukturze nie ma pustych bajtów do wyrównania 32 bit. Jest ciaśniutko upchane jedno za drugim
  uint16_t magic;
  uint8_t  groupId;
  uint8_t  type;
  uint8_t  seq;
  uint8_t  targetMac[6]; // Adresat przy odpowiedziach broadcast
  int16_t  tempX100;     // Temperatura * 100 (np. 2345 = 23.45 C; -9999 = brak)
  int16_t  humX10;       // Wilgotność * 10 (-1 = brak)
  uint8_t  btnState;     // 0 = RELEASED/OK, 1 = PRESSED/ALARM
  uint8_t  ledState;     // 0 = OFF, 1 = ON
  uint8_t  channel;      // Aktualny kanał Wi-Fi bramki
} EspNowPacket;
// ============================================================

typedef struct {
  uint8_t      srcMac[6];
  int8_t       rssi;
  EspNowPacket pkt;
} RxItem;

struct NodeInfo {
  uint8_t       mac[6];
  String        id;
  String        temp;
  String        btn;
  String        led;
  int8_t        rssi;
  unsigned long lastSeenMs;
};

static const uint8_t BROADCAST_MAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

WebServer webServer(80);
QueueHandle_t rxQueue = nullptr;

NodeInfo nodes[MAX_NODES];
int nodeCount = 0;
uint8_t currentChannel = 1;
wifi_interface_t espNowIf = WIFI_IF_AP;
uint8_t txSeq = 0;

// Callback odbioru (kontekst zadania Wi-Fi) - tylko szybkie wrzucenie do kolejki
void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(EspNowPacket) || rxQueue == nullptr) return;

  RxItem item;
  memcpy(item.srcMac, info->src_addr, 6);
  item.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  memcpy(&item.pkt, data, sizeof(EspNowPacket));

  if (item.pkt.magic != PROTO_MAGIC || item.pkt.groupId != GROUP_ID) return;
  xQueueSend(rxQueue, &item, 0);
}

bool registerPeer(const uint8_t *mac, bool encrypted) {
  if (esp_now_is_peer_exist(mac)) return true;

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = 0; // 0 = aktualny kanał radia Wi-Fi
  peer.ifidx   = espNowIf;
  peer.encrypt = encrypted;
  if (encrypted) {
    memcpy(peer.lmk, LMK_KEY, 16);
  }
  esp_err_t res = esp_now_add_peer(&peer);
  if (res != ESP_OK) {
    Serial.printf("[ESP-NOW] Błąd add_peer (err=0x%x)\n", res);
    return false;
  }
  return true;
}

int findNodeByMac(const uint8_t *mac) {
  for (int i = 0; i < nodeCount; i++) {
    if (memcmp(nodes[i].mac, mac, 6) == 0) return i;
  }
  return -1;
}

int findOrCreateNode(const uint8_t *mac) {
  int idx = findNodeByMac(mac);
  if (idx >= 0) return idx;

  if (nodeCount >= MAX_NODES) {
    Serial.println("[GW] Osiągnięto limit MAX_NODES!");
    return -1;
  }

  // Rejestracja peera w warstwie ESP-NOW
  if (!registerPeer(mac, USE_ENCRYPTION == 1)) return -1;

  char idBuf[16];
  snprintf(idBuf, sizeof(idBuf), "node_%02X%02X", mac[4], mac[5]);

  memcpy(nodes[nodeCount].mac, mac, 6);
  nodes[nodeCount].id         = String(idBuf);
  nodes[nodeCount].temp       = "--";
  nodes[nodeCount].btn        = "--";
  nodes[nodeCount].led        = "OFF";
  nodes[nodeCount].rssi       = 0;
  nodes[nodeCount].lastSeenMs = millis();

  Serial.printf("[GW] Nowy węzeł zarejestrowany: %s\n", idBuf);
  return nodeCount++;
}

void sendLedCommand(const uint8_t *mac, bool turnOn) {
  EspNowPacket pkt = {};
  pkt.magic    = PROTO_MAGIC;
  pkt.groupId  = GROUP_ID;
  pkt.type     = PKT_CMD_LED;
  pkt.seq      = txSeq++;
  pkt.ledState = turnOn ? 1 : 0;
  esp_now_send(mac, (uint8_t*)&pkt, sizeof(pkt));
}

void processRxQueue() {
  RxItem item;
  while (xQueueReceive(rxQueue, &item, 0) == pdTRUE) {
    switch (item.pkt.type) {
      case PKT_DISCOVER: {
        int idx = findOrCreateNode(item.srcMac);
        if (idx >= 0) {
          nodes[idx].lastSeenMs = millis();
          nodes[idx].rssi = item.rssi;

          // Odpowiedź broadcast z targetMac działa w trybie szyfrowanym i nieszyfrowanym
          EspNowPacket ack = {};
          ack.magic   = PROTO_MAGIC;
          ack.groupId = GROUP_ID;
          ack.type    = PKT_DISCOVER_ACK;
          ack.seq     = txSeq++;
          ack.channel = currentChannel;
          memcpy(ack.targetMac, item.srcMac, 6);

          esp_now_send(BROADCAST_MAC, (uint8_t*)&ack, sizeof(ack));
          Serial.printf("[DISCOVER] Sparowano %s (RSSI: %d dBm, ch: %d)\n",
                        nodes[idx].id.c_str(), item.rssi, currentChannel);
        }
        break;
      }

      case PKT_TELEMETRY: {
        int idx = findOrCreateNode(item.srcMac);
        if (idx >= 0) {
          char tBuf[16];
          if (item.pkt.tempX100 > -9000) {
            snprintf(tBuf, sizeof(tBuf), "%.2f", item.pkt.tempX100 / 100.0f);
            nodes[idx].temp = String(tBuf);
          }
          nodes[idx].btn        = item.pkt.btnState ? "PRESSED" : "RELEASED";
          nodes[idx].led        = item.pkt.ledState ? "ON" : "OFF";
          nodes[idx].rssi       = item.rssi;
          nodes[idx].lastSeenMs = millis();

          Serial.printf("[RX] %s | T=%s *C | BTN=%s | LED=%s | RSSI=%d dBm\n",
                        nodes[idx].id.c_str(), nodes[idx].temp.c_str(),
                        nodes[idx].btn.c_str(), nodes[idx].led.c_str(), item.rssi);
        }
        break;
      }

      default:
        break;
    }
  }
}

// ================= SERWER WWW (BEZ ZMIAN) =================
void handleRoot() {
  unsigned long now = millis();

  String html = "<!DOCTYPE html><html lang='pl'><head><meta charset='UTF-8'>";
  html += "<meta http-equiv='refresh' content='1'>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
  html += "<title>Bramka Edge ESP-NOW - Grupa " + String(GROUP_ID) + "</title>";
  html += "<style>body{font-family:sans-serif;margin:20px;background:#f4f6f8;}";
  html += "table{border-collapse:collapse;width:100%;max-width:750px;background:#fff;}";
  html += "th,td{border:1px solid #ddd;padding:10px;text-align:center;}";
  html += "th{background:#1f2937;color:#fff;}";
  html += ".on{color:#15803d;font-weight:bold;} .off{color:#b91c1c;font-weight:bold;}";
  html += ".pressed{background:#fde047;color:#000;font-weight:bold;}";
  html += "a.btn{padding:6px 12px;text-decoration:none;border-radius:4px;color:#fff;margin:2px;display:inline-block;}";
  html += ".b-on{background:#16a34a;} .b-off{background:#dc2626;} .b-all{background:#2563eb;}</style></head><body>";

  html += "<h2>Bramka Edge (ESP-NOW) - Grupa " + String(GROUP_ID) + "</h2>";
  html += "<p><b>SoftAP:</b> " + AP_SSID + " (" + WiFi.softAPIP().toString() + ")";
  if (WiFi.status() == WL_CONNECTED) {
    html += " | <b>LAN (STA):</b> " + WiFi.localIP().toString();
  }
  html += " | <b>Kanał:</b> " + String(currentChannel);
  html += " | <b>Węzły:</b> " + String(nodeCount) + "/" + String(MAX_NODES) + "</p>";

  html += "<p><a class='btn b-all' href='/cmd?node=all&state=ON'>WSZYSTKIE LED ON</a> ";
  html += "<a class='btn b-off' href='/cmd?node=all&state=OFF'>WSZYSTKIE LED OFF</a></p>";

  html += "<table><tr><th>Węzeł (ID)</th><th>Status</th><th>Temperatura</th><th>Przycisk</th><th>LED</th><th>Sterowanie</th></tr>";
  for (int i = 0; i < nodeCount; i++) {
    bool isOnline      = (now - nodes[i].lastSeenMs) < NODE_TIMEOUT_MS;
    String statusText  = isOnline ? "ONLINE" : "OFFLINE";
    String statusClass = isOnline ? "on" : "off";
    String btnClass    = (nodes[i].btn == "PRESSED" || nodes[i].btn == "ALARM") ? "pressed" : "";

    html += "<tr>";
    html += "<td><b>" + nodes[i].id + "</b></td>";
    html += "<td class='" + statusClass + "'>" + statusText + "</td>";
    html += "<td>" + nodes[i].temp + " &deg;C</td>";
    html += "<td class='" + btnClass + "'>" + nodes[i].btn + "</td>";
    html += "<td>" + nodes[i].led + "</td>";
    html += "<td>";
    html += "<a class='btn b-on' href='/cmd?node=" + nodes[i].id + "&state=ON'>ON</a>";
    html += "<a class='btn b-off' href='/cmd?node=" + nodes[i].id + "&state=OFF'>OFF</a>";
    html += "</td></tr>";
  }
  if (nodeCount == 0) {
    html += "<tr><td colspan='6'>Oczekiwanie na sparowanie węzłów ESP-NOW...</td></tr>";
  }
  html += "</table></body></html>";

  webServer.sendHeader("Connection", "close");
  webServer.send(200, "text/html", html);
}

void handleCommand() {
  if (webServer.hasArg("node") && webServer.hasArg("state")) {
    String target = webServer.arg("node");
    String state  = webServer.arg("state");
    bool turnOn   = (state == "ON" || state == "1");

    if (target == "all") {
      for (int i = 0; i < nodeCount; i++) {
        sendLedCommand(nodes[i].mac, turnOn);
        nodes[i].led = turnOn ? "ON" : "OFF";
      }
      Serial.printf("[WWW -> ESP-NOW] ALL => %s\n", state.c_str());
    } else {
      for (int i = 0; i < nodeCount; i++) {
        if (nodes[i].id == target) {
          sendLedCommand(nodes[i].mac, turnOn);
          nodes[i].led = turnOn ? "ON" : "OFF";
          Serial.printf("[WWW -> ESP-NOW] %s => %s\n", target.c_str(), state.c_str());
          break;
        }
      }
    }
  }
  webServer.sendHeader("Connection", "close");
  webServer.sendHeader("Location", "/");
  webServer.send(303);
}
// ==========================================================

void setupWiFi() {
  WiFi.persistent(false);
  currentChannel = 1 + ((GROUP_ID * 3) % 11);

  if (strlen(STA_SSID) > 0) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(STA_SSID, STA_PASS);
    Serial.printf("Łączenie z LAN %s", STA_SSID);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 8000) {
      delay(300);
      Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
      currentChannel = WiFi.channel();
      Serial.printf("LAN OK! IP: %s (kanał %d)\n",
                    WiFi.localIP().toString().c_str(), currentChannel);
    } else {
      Serial.println("Brak LAN - przełączam w czysty tryb SoftAP.");
      WiFi.disconnect(true);
      WiFi.mode(WIFI_AP);
    }
  } else {
    WiFi.mode(WIFI_AP);
  }

  // SoftAP obsługuje tylko przeglądarki WWW (4 sloty w zupełności wystarczą)
  WiFi.softAP(AP_SSID.c_str(), AP_PASS, currentChannel, 0, 4);
  WiFi.setSleep(false);
  WiFi.setTxPower(WIFI_POWER_11dBm);

  espNowIf = WIFI_IF_AP; // Aktywny zarówno w WIFI_AP, jak i w WIFI_AP_STA
  Serial.printf("SoftAP: %s | IP: %s | Kanał: %d | MAC AP: %s\n",
                AP_SSID.c_str(), WiFi.softAPIP().toString().c_str(),
                currentChannel, WiFi.softAPmacAddress().c_str());
}

void setupEspNow() {
  rxQueue = xQueueCreate(16, sizeof(RxItem));

  if (esp_now_init() != ESP_OK) {
    Serial.println("BŁĄD: nie udało się uruchomić ESP-NOW!");
    while (1) delay(1000);
  }

#if USE_ENCRYPTION == 1
  esp_now_set_pmk(PMK_KEY);
#endif

  esp_now_register_recv_cb(onDataRecv);
  registerPeer(BROADCAST_MAC, false); // Broadcast zawsze nieszyfrowany

  // Powiadom ewentualne już działające węzły, że bramka zrestartowała się i trzeba się sparować
  EspNowPacket resetPkt = {};
  resetPkt.magic   = PROTO_MAGIC;
  resetPkt.groupId = GROUP_ID;
  resetPkt.type    = PKT_GATEWAY_RESET;
  for (int i = 0; i < 3; i++) {
    esp_now_send(BROADCAST_MAC, (uint8_t*)&resetPkt, sizeof(resetPkt));
    delay(40);
  }
}

void setup() {
  Serial.begin(115200);
  delay(400);

  setupWiFi();
  setupEspNow();

  webServer.on("/", handleRoot);
  webServer.on("/cmd", handleCommand);
  webServer.on("/favicon.ico", []() {
    webServer.sendHeader("Connection", "close");
    webServer.send(204);
  });
  webServer.begin();

  Serial.printf("Bramka ESP-NOW gotowa (szyfrowanie: %s, max nodów: %d).\n",
                USE_ENCRYPTION ? "TAK" : "NIE", MAX_NODES);
}

void loop() {
  processRxQueue();
  webServer.handleClient();
  delay(2);
}