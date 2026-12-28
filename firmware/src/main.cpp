#include <Arduino.h>
#include <sdkconfig.h>
#include <esp_system.h>
#include <esp_task_wdt.h>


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
#include "lang.h"

/** Proč deska naběhla — do Hlášení, ať je vidět výpadek proudu nebo zamrznutí. */
static void logResetReason() {
  const char *msg = nullptr;
  const char *type = "boot";
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: msg = L("Deska naběhla po zapnutí napájení.", "Board started after power-on."); break;
    case ESP_RST_BROWNOUT: msg = L("Restart: pokles napětí — slabý zdroj nebo kabel, zkontroluj napájení.", "Restart: voltage drop — weak supply or cable, check the power."); type = "alarm"; break;
    case ESP_RST_TASK_WDT:
    case ESP_RST_INT_WDT:
    case ESP_RST_WDT: msg = L("Restart: deska zamrzla, hlídací pes ji restartoval.", "Restart: the board froze, the watchdog restarted it."); type = "alarm"; break;
    case ESP_RST_PANIC: msg = L("Restart: chyba programu (pád). Když se opakuje, pošli hlášení.", "Restart: program error (crash). If it repeats, please report it."); type = "alarm"; break;
    case ESP_RST_SW: msg = L("Deska se restartovala sama (uložení nebo aktualizace).", "Board restarted itself (save or update)."); break;
    case ESP_RST_EXT: msg = L("Restart tlačítkem RESET.", "Restart with the RESET button."); break;
    default: msg = L("Deska naběhla.", "Board started."); break;
  }
  journalPush(type, msg);
}

/** Hlídací pes: když hlavní smyčka 30 s neodpoví (zaseklá sběrnice, chyba), deska se sama restartuje. */
static void startWatchdog() {
  esp_task_wdt_config_t cfg = {};
  cfg.timeout_ms = 30000;
  cfg.idle_core_mask = 0;
  cfg.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);
  esp_task_wdt_add(nullptr);
}

void setup() {
  Serial.begin(115200);
  serialCfgBegin();
  delay(400);
  Serial.println();
  Serial.println("Plugo " ESP_OS_VERSION " (c) 2026 Tonda Skolas");
  bootConfig();
  journalInit();
  logResetReason();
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
  webReady();
  startWatchdog();
}

void loop() {
  esp_task_wdt_reset();
  stateLock();  // web (vlastní vlákno) mezitím nemění nastavení ani stav
  wsLoop();
  bleProvLoop();
  netLoop();
  mqttLoop();
  engineTick();
  storeLoop();
  serialCfgLoop();
  bleSensorsLoop();
  espnowLoop();
  stateUnlock();
  taskYIELD();  // ať čekající web dostane zámek hned
}
