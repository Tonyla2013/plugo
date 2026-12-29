#include "ble_prov.h"

#include <ArduinoJson.h>

#include "config.h"
#include "journal.h"
#include "net.h"
#include "web.h"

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

/* Zabezpečení: Wi‑Fi jde přes Bluetooth změnit jen v režimu nastavení (deska není připojená k síti)
   a jen prvních 10 minut po startu; je-li nastavený PIN, musí ho zápis obsahovat ("pin"). Dřív mohl
   kdokoli v dosahu kdykoli přesměrovat desku na svou síť. Zápis se provede ve smyčce, ne ve vlákně BLE. */
static const uint32_t kWindowMs = 10UL * 60UL * 1000UL;
static portMUX_TYPE provMux = portMUX_INITIALIZER_UNLOCKED;
static bool pending = false;
static char pSsid[33], pPass[65], pPin[17];
static bool advStopped = false;

class WifiProvCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *chr, NimBLEConnInfo &) override {
    if (millis() > kWindowMs || WiFi.status() == WL_CONNECTED) return;
    std::string raw = chr->getValue();
    if (raw.empty() || raw.size() > 256) return;
    JsonDocument doc;
    if (deserializeJson(doc, raw.c_str())) return;
    const char *ssid = doc["ssid"] | "";
    if (!ssid[0]) return;
    portENTER_CRITICAL(&provMux);
    strlcpy(pSsid, ssid, sizeof pSsid);
    strlcpy(pPass, doc["password"] | "", sizeof pPass);
    strlcpy(pPin, doc["pin"] | "", sizeof pPin);
    pending = true;
    portEXIT_CRITICAL(&provMux);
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
    NimBLEDevice::init("Plugo");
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
#if ESP_OS_BLE && defined(ESP_OS_BLE_PROV) && ESP_OS_BLE_PROV
  if (!advStopped && (millis() > kWindowMs || WiFi.status() == WL_CONNECTED)) {
    if (NimBLEDevice::getAdvertising()) NimBLEDevice::getAdvertising()->stop();
    advStopped = true;
    journalPush("ble", "Provisioning off");
  }
  if (!pending) return;
  char ssid[33], pass[65], pin[17];
  portENTER_CRITICAL(&provMux);
  memcpy(ssid, pSsid, sizeof ssid);
  memcpy(pass, pPass, sizeof pass);
  memcpy(pin, pPin, sizeof pin);
  pending = false;
  portEXIT_CRITICAL(&provMux);
  if (!webPinCheck(pin)) {
    journalPush("alarm", "BLE provisioning: wrong PIN");
    return;
  }
  stateLock();
  gCfg.ssid = ssid;
  gCfg.pass = pass;
  saveNow();
  stateUnlock();
  journalPush("wifi", "BLE provisioning");
  netConnectSta();
#endif
}