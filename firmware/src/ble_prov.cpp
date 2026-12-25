#include "ble_prov.h"

#include <ArduinoJson.h>

#include "config.h"
#include "journal.h"
#include "net.h"

#if __has_include(<NimBLEDevice.h>)
#include <NimBLEDevice.h>
#include <WiFi.h>
#define ESP_OS_BLE 1
#else
#define ESP_OS_BLE 0
#endif

#if ESP_OS_BLE

static const char *kSvc = "6e400001-5a5a-5a5a-5a5a-5a5a5a5a5a5a";
static const char *kWifiChr = "6e400002-5a5a-5a5a-5a5a-5a5a5a5a5a5a";

class WifiProvCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *chr, NimBLEConnInfo &) override {
    std::string raw = chr->getValue();
    if (raw.empty()) return;
    JsonDocument doc;
    if (deserializeJson(doc, raw.c_str())) return;
    const char *ssid = doc["ssid"] | "";
    const char *pass = doc["password"] | "";
    if (!ssid[0]) return;
    gCfg.ssid = String(ssid).substring(0, 32);
    gCfg.pass = String(pass).substring(0, 64);
    saveNow();
    journalPush("wifi", "BLE provisioning");
    netConnectSta();
  }
};

#endif

void bleProvBegin() {
#if ESP_OS_BLE
  // Soft-disable by default if previous boot loop — set ESP_OS_BLE_PROV=1 to enable.
#if !defined(ESP_OS_BLE_PROV) || !ESP_OS_BLE_PROV
  Serial.println("BLE provisioning compiled but inactive (set -DESP_OS_BLE_PROV=1)");
  return;
#else
  if (!NimBLEDevice::isInitialized()) {
    WiFi.setSleep(true);  // Bluetooth vedle Wi‑Fi vyžaduje úsporný režim Wi‑Fi (jinak abort v coex)
    NimBLEDevice::init("ESP-OS");
  }
  NimBLEServer *server = NimBLEDevice::createServer();
  if (!server) return;
  NimBLEService *svc = server->createService(kSvc);
  if (!svc) return;
  NimBLECharacteristic *chr = svc->createCharacteristic(kWifiChr, NIMBLE_PROPERTY::WRITE);
  if (!chr) return;
  chr->setCallbacks(new WifiProvCallbacks());
  svc->start();
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  if (!adv) return;
  adv->addServiceUUID(kSvc);
  adv->start();
  journalPush("ble", "Provisioning ready");
#endif
#endif
}

void bleProvLoop() {
  (void)0;
}