#include <WiFi.h>
#include <WebServer.h>
#include <PicoMQTT.h> //  Zainstaluj bibliotekę: PicoMQTT

// ================= KONFIGURACJA GRUPY =================
#define GROUP_ID 1                   // Zmień na 1, 2, 3... dla każdej grupy w sali
#define MAX_AP_CLIENTS 6             // Max 4-5 węzłów ESP32 + przeglądarka
#define MAX_NODES 8                  // Rozmiar tablicy śledzonych węzłów

// Opcjonalna sieć lokalna (zostaw "" aby działać w czystym trybie SoftAP)
const char* STA_SSID = "NazwaWaszegoWiFi";           // np. "Siec_Lab_WiFi"
const char* STA_PASS = "HasłoWaszegoWiFi";           // hasło do sieci lokalnej

const String AP_SSID = "IIoT_Grupa_" + String(GROUP_ID); // Nie ruszać! Generowanie automagicznie
const char*  AP_PASS = "12345678";   // Minimum 8 znaków dla WPA2. Tez nie ruszać!
// ======================================================

PicoMQTT::Server mqtt;
WebServer webServer(80);

struct NodeInfo {
  String id;
  String temp;
  String status;
  String led;
  unsigned long lastSeenMs;
};

NodeInfo nodes[MAX_NODES];
int nodeCount = 0;

// Wyszukuje lub rejestruje nowy węzeł w tablicy bramki
int findOrCreateNode(const String& id) {
  for (int i = 0; i < nodeCount; i++) {
    if (nodes[i].id == id) return i;
  }
  if (nodeCount < MAX_NODES) {
    nodes[nodeCount] = { id, "--", "UNKNOWN", "OFF", millis() };
    return nodeCount++;
  }
  return -1;
}

// Wyciąga <nodeId> z topiku o strukturze: iiot/<nodeId>/<parametr>
String extractNodeId(const char* topic) {
  String t(topic);
  int firstSlash  = t.indexOf('/');
  int secondSlash = t.indexOf('/', firstSlash + 1);
  if (firstSlash == -1 || secondSlash == -1) return "";
  return t.substring(firstSlash + 1, secondSlash);
}

// Obsługa strony głównej - prosty panel M2P (bramka MQTT <-> HTTP)
void handleRoot() {
  String html = "<!DOCTYPE html><html lang='pl'><head><meta charset='UTF-8'>";
  html += "<meta http-equiv='refresh' content='3'>"; // Auto-odświeżanie co 3s
  html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
  html += "<title>Bramka Edge - Grupa " + String(GROUP_ID) + "</title>";
  html += "<style>body{font-family:sans-serif;margin:20px;background:#f4f6f8;}";
  html += "table{border-collapse:collapse;width:100%;max-width:700px;background:#fff;}";
  html += "th,td{border:1px solid #ddd;padding:10px;text-align:center;}";
  html += "th{background:#1f2937;color:#fff;}";
  html += ".on{color:#15803d;font-weight:bold;} .off{color:#b91c1c;font-weight:bold;}";
  html += "a.btn{padding:6px 12px;text-decoration:none;border-radius:4px;color:#fff;margin:2px;display:inline-block;}";
  html += ".b-on{background:#16a34a;} .b-off{background:#dc2626;} .b-all{background:#2563eb;}</style></head><body>";

  html += "<h2>Bramka Edge / Broker MQTT - Grupa " + String(GROUP_ID) + "</h2>";
  html += "<p><b>SoftAP:</b> " + AP_SSID + " (" + WiFi.softAPIP().toString() + ")";
  if (WiFi.status() == WL_CONNECTED) {
    html += " | <b>LAN (STA):</b> " + WiFi.localIP().toString();
  }
  html += " | <b>Klienci WiFi AP:</b> " + String(WiFi.softAPgetStationNum()) + "</p>";

  // Sterowanie grupowe (broadcast MQTT)
  html += "<p><a class='btn b-all' href='/cmd?node=all&state=ON'>WSZYSTKIE LED ON</a> ";
  html += "<a class='btn b-off' href='/cmd?node=all&state=OFF'>WSZYSTKIE LED OFF</a></p>";

  html += "<table><tr><th>Węzeł (ID)</th><th>Status (LWT)</th><th>Temperatura</th><th>LED</th><th>Sterowanie</th></tr>";
  for (int i = 0; i < nodeCount; i++) {
    String statusClass = (nodes[i].status == "ONLINE") ? "on" : "off";
    html += "<tr>";
    html += "<td><b>" + nodes[i].id + "</b></td>";
    html += "<td class='" + statusClass + "'>" + nodes[i].status + "</td>";
    html += "<td>" + nodes[i].temp + " &deg;C</td>";
    html += "<td>" + nodes[i].led + "</td>";
    html += "<td>";
    html += "<a class='btn b-on' href='/cmd?node=" + nodes[i].id + "&state=ON'>ON</a>";
    html += "<a class='btn b-off' href='/cmd?node=" + nodes[i].id + "&state=OFF'>OFF</a>";
    html += "</td></tr>";
  }
  if (nodeCount == 0) {
    html += "<tr><td colspan='5'>Oczekiwanie na podłączenie węzłów MQTT...</td></tr>";
  }
  html += "</table></body></html>";

  webServer.send(200, "text/html", html);
}

// Obsługa kliknięcia przycisku na stronie WWW -> publikacja komendy po MQTT
void handleCommand() {
  if (webServer.hasArg("node") && webServer.hasArg("state")) {
    String target = webServer.arg("node");
    String state  = webServer.arg("state");
    String topic  = "iiot/" + target + "/led";

    // Publikacja z samego brokera do podłączonych klientów
    mqtt.publish(topic, state);
    Serial.printf("[WWW -> MQTT] %s => %s\n", topic.c_str(), state.c_str());

    // Aktualizacja stanu w tabeli WWW
    if (target == "all") {
      for (int i = 0; i < nodeCount; i++) nodes[i].led = state;
    } else {
      int idx = findOrCreateNode(target);
      if (idx >= 0) nodes[idx].led = state;
    }
  }
  // Przekierowanie z powrotem na stronę główną
  webServer.sendHeader("Location", "/");
  webServer.send(303);
}

void setupWiFi() {
  int apChannel = 1 + ((GROUP_ID * 3) % 11); // Rozdzielenie kanałów dla różnych grup

  if (strlen(STA_SSID) > 0) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(STA_SSID, STA_PASS);
    Serial.printf("Łączenie z siecią lokalną %s", STA_SSID);

    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 8000) {
      delay(300);
      Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
      apChannel = WiFi.channel(); // KRYTYCZNE: AP musi pracować na kanale routera STA
      Serial.printf("Połączono z LAN! IP: %s (kanał %d)\n",
                    WiFi.localIP().toString().c_str(), apChannel);
    } else {
      // Jeśli brak LAN, wyłącz STA aby skanowanie w tle nie zrywało klientów SoftAP
      Serial.println("Brak połączenia z LAN - przełączam w czysty tryb SoftAP.");
      WiFi.disconnect(true);
      WiFi.mode(WIFI_AP);
    }
  } else {
    WiFi.mode(WIFI_AP);
  }

  WiFi.softAP(AP_SSID.c_str(), AP_PASS, apChannel, 0, MAX_AP_CLIENTS);
  WiFi.setSleep(false);
  Serial.printf("SoftAP uruchomiony: %s | Hasło: %s | IP: %s | Kanał: %d\n",
                AP_SSID.c_str(), AP_PASS, WiFi.softAPIP().toString().c_str(), apChannel);
}

void setup() {
  Serial.begin(115200);
  delay(500);
  setupWiFi();

  // Subskrypcje lokalne brokera - zbieranie telemetrii i statusów LWT
  mqtt.subscribe("iiot/+/temp", [](const char* topic, const char* payload) {
    String id = extractNodeId(topic);
    if (id.length() == 0) return;
    int idx = findOrCreateNode(id);
    if (idx >= 0) {
      nodes[idx].temp = String(payload);
      nodes[idx].status = "ONLINE";
      nodes[idx].lastSeenMs = millis();
    }
    Serial.printf("[MQTT] %s: %s°C\n", id.c_str(), payload);
  });

  mqtt.subscribe("iiot/+/status", [](const char* topic, const char* payload) {
    String id = extractNodeId(topic);
    if (id.length() == 0) return;
    int idx = findOrCreateNode(id);
    if (idx >= 0) {
      nodes[idx].status = String(payload);
      nodes[idx].lastSeenMs = millis();
    }
    Serial.printf("[LWT/STATUS] %s -> %s\n", id.c_str(), payload);
  });

  mqtt.begin();

  // Uruchomienie serwera WWW
  webServer.on("/", handleRoot);
  webServer.on("/cmd", handleCommand);
  webServer.begin();
  Serial.println("Broker MQTT (port 1883) i Serwer WWW (port 80) gotowe.");
}

void loop() {
  mqtt.loop();
  webServer.handleClient();
  delay(2);
}