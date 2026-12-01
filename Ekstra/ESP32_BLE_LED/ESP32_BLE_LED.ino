#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>

#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b" // Identufikator usługi
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8" // Identyfikator charakterystyk

BLEServer* pServer = NULL;
BLEService* pService = NULL;
BLECharacteristic* pCharacteristic = NULL;
bool deviceConnected = false;
int ledPin = 2; // Pin, do którego podłączona jest dioda LED

class MyServerCallbacks: public BLEServerCallbacks { // Klasa i funkcje obsługujące połączenie BLE
    void onConnect(BLEServer* pServer) {
      deviceConnected = true;
      Serial.println("Urządzenie połączone");
    };

    void onDisconnect(BLEServer* pServer) {
      deviceConnected = false;
      Serial.println("Urządzenie rozłączone");
      pServer->startAdvertising(); // Po rozłączaniu płytka powinna rozgłosić ponownie swoją obecność 
    }
};

void setup() {
  Serial.begin(115200);
  pinMode(ledPin, OUTPUT);

  BLEDevice::init("ESP32_LED_Control"); // Zmień nazwę na wlasną
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new MyServerCallbacks());

  pService = pServer->createService(SERVICE_UUID);
  pCharacteristic = pService->createCharacteristic( // Tworzymu usługę
                      CHARACTERISTIC_UUID, // Nasza charakterystyka
                      BLECharacteristic::PROPERTY_READ | // Ma być do odczytu
                      BLECharacteristic::PROPERTY_WRITE | // do zapisu
                      BLECharacteristic::PROPERTY_NOTIFY // i moze wysyłać powiadomienia
                    );
  pCharacteristic->setValue("0");
  pService->start();

  BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06);
  BLEDevice::startAdvertising(); // Uruchamiamy rozgłaszanie urządzenia i gotowość do połączenia
  Serial.println("Czekam na połączenie BLE...");
}

void loop() {
  if (deviceConnected) {
    String valueStr = pCharacteristic->getValue().c_str(); // Wartość jako String
    int stan = valueStr.toInt(); // Zamień string na wartość liczbową

    if(stan == 0 || stan == 1) { // Sprawdź, czy wartość to wymagane 1 lub 0
      Serial.print("Otrzymano: ");
      Serial.println(valueStr);

      if (stan == 1) {
        digitalWrite(ledPin, HIGH);
        Serial.println("LED włączony");
      } else if (stan == 0) {
        digitalWrite(ledPin, LOW);
        Serial.println("LED wyłączony");
      }
    }
  }
  delay(50);
}
