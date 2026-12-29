#pragma once

#include <ArduinoJson.h>

#include "config.h"

void doserBegin();
void doserStopChanged();  // před přestavbou expandérů: vypni dávky, jejichž čerpadlo se změnilo
void doserRebind();
void doserTick(uint32_t now);
bool doserRequest(const String &id, float ml);
void doserWriteHistory(JsonArray &out);