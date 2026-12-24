#pragma once

#include <Arduino.h>

/* Bezdrátové teploměry přes Bluetooth (BLE) — deska jen poslouchá vysílání (pasivní sken),
 * nic se nepáruje. Umí tyto formáty:
 *   - pvvx / ATC1441 (Xiaomi LYWSD03MMC, MHO-C401, CGG1… s upraveným firmwarem), služba 0x181A
 *   - BTHome v2 nešifrovaný (pvvx, Shelly BLU H&T, ESPHome…), služba 0xFCD2
 *   - Xiaomi MiBeacon nešifrovaný (LYWSDCGQ, MJ_HT_V1, Mi Flora…), služba 0xFE95
 *   - Govee H5072/H5075/H5101/H5102/H5174/H5177 a H5074 (data výrobce 0xEC88)
 * ESP32-S2 Bluetooth nemá — tam je všechno vypnuté a bleSensorsAvailable() vrací false. */

struct BleReading {
  float temp = 0, hum = 0, batt = 0;
  bool hasTemp = false, hasHum = false, hasBatt = false;
  int rssi = 0;
  uint32_t ageS = 0;  // kolik sekund je od posledního vysílání
};

bool bleSensorsAvailable();
// Volat z loop(): skener běží, jen když ho návrh potřebuje (čidlo „ble“) nebo se zrovna hledá.
void bleSensorsLoop();
// Hodnoty zařízení s adresou „A4:C1:38:12:34:56“ (velikost písmen nevadí). false = deska ho zatím neslyšela.
bool bleSensorsGet(const String &addr, BleReading &out);
// /api/ble: spustí hledání na 2 minuty a vrátí, co deska slyší.
String bleSensorsJson();
// Autotest dekodérů na vzorových paketech: „6/6 BTHome:ok pvvx:ok …“
String bleSelfTest();
// Uvolní Bluetooth z RAM (před zpracováním velkého návrhu); bleSensorsLoop ho podle potřeby zase zapne.
void bleSensorsRelease();
