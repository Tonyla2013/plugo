#include <Arduino.h>
#include <sdkconfig.h>


#include "app.h"
#include "config.h"
#include "engine.h"
#include "mqtt.h"
#include "net.h"
#include "web.h"
#include "journal.h"
#include "ws.h"
#include "ble_prov.h"
#include "serial_cfg.h"
#include "ble_sensors.h"
#include "espnow_link.h"

void setup() {
  Serial.begin(115200);
  serialCfgBegin();
  delay(400);
  Serial.println();
  Serial.println("ESP OS " ESP_OS_VERSION " (c) 2026 Tonda Skolas");
  bootConfig();
  journalInit();
  // AP musí naběhnout dřív než senzory/engine — při hang v I2C by jinak
  // deska nevysílala žádnou síť a vypadala „mrtvá“.
  netBegin();
  webBegin();
  wsBegin();
  Serial.print("Wi-Fi ");
  Serial.println(netApName());
  Serial.println("http://192.168.4.1");
  engineBegin();
  mqttBegin();
  // BLE provisioning po Wi‑Fi (NimBLE + SoftAP koexistence).
  bleProvBegin();
}

void loop() {
  webLoop();
  wsLoop();
  bleProvLoop();
  netLoop();
  mqttLoop();
  engineTick();
  storeLoop();
  serialCfgLoop();
  bleSensorsLoop();
  espnowLoop();
}
