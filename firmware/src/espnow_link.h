#pragma once

#include <Arduino.h>

/* ESP-NOW — desky si posílají hodnoty čidel napřímo, bez routeru.
 * Deska se zapnutým sdílením (návrh: espnow.share) každých 5 s vyšle všem v dosahu (broadcast)
 * hodnoty svých čidel. Jiná deska je použije jako čidlo se zdrojem „espnow“
 * (block.remote = „AA:BB:CC:DD:EE:FF/idKarty“).
 * Pozor: ESP-NOW jde jen po stejném Wi‑Fi kanálu. Desky ve stejné domácí Wi‑Fi ho mají stejný samy;
 * deska bez domácí Wi‑Fi vysílá na kanálu 6. */

struct RemoteReading {
  float value = 0;
  bool valid = false;
  uint32_t ageS = 0;
};

void espnowLoop();
// Hodnota z jiné desky („MAC/id“). false = zatím nic nepřišlo.
bool espnowGet(const String &remote, RemoteReading &out);
// /api/espnow: zapne na 2 minuty příjem (i bez vzdálených čidel v návrhu) a vrátí, co deska slyší.
String espnowJson();
// Autotest příjmu bez druhé desky: „4/4 prijem:ok …“
String espnowSelfTest();
