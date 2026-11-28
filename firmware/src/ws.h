#pragma once

#include <ArduinoJson.h>

void wsBegin();
void wsLoop();
void wsBroadcastState(const String &json);
void wsBroadcastJournal();