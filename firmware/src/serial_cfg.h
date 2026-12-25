#pragma once

/* Nastavení přes USB (sériovou linku) — používá ho instalační stránka v prohlížeči
 * (Web Serial), aby po nahrání firmwaru rovnou nahrála i návrh (Wi‑Fi, prvky…).
 *
 * Řádkový protokol, 115200 Bd, řádky končí \n. Deska odpovídá řádky začínajícími "@ESPOS".
 *   @CFG HELLO            → @ESPOS HELLO <verze> <deska> <bakeId> <prvků> <ota|noota>
 *   @CFG BEGIN <bajtů>    → @ESPOS READY | @ESPOS ERR <důvod>
 *   @CFG D <data>         → @ESPOS ACK <přijato bajtů>   (data = kus JSONu, max 200 B na řádek)
 *   @CFG END <crc32 hex>  → @ESPOS DONE <prvků> a restart | @ESPOS ERR <důvod>
 *   @CFG ABORT            → @ESPOS ABORTED
 *   @CFG CAP              → @ESPOS CAP {json}  (RAM, úložiště, program, ota — jako cap v /api/state)
 *   @CFG ESPNOW           → @ESPOS ESPNOW {json}  (ESP-NOW: stav a co deska slyší, jako /api/espnow)
 *   @CFG ESPNOWTEST       → @ESPOS ESPNOWTEST 4/4 …  (autotest příjmu)
 *   @CFG BLE              → @ESPOS BLE {json}  (co deska slyší přes Bluetooth, jako /api/ble)
 * Ostatní řádky deska ignoruje. */

void serialCfgBegin();  // v setup() hned po Serial.begin
void serialCfgLoop();
