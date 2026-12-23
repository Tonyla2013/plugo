#pragma once

#include <ArduinoJson.h>
#include "config.h"

void engineBegin();
void engineTick();
void engineNoteConfig();
void engineKick();  // v3.1: vyhodnoť hned (po příkazu z webu)
void engineWriteState(JsonObject blocks);
bool engineWriteHistory(const String &id, bool longRange, JsonObject out);
int engineSecondOfDay();
const char *engineTimeSource();
void engineSetManualTime(int secondOfDay);
bool engineUseNetworkTime();
void engineStartPwmSim(const String *ids, int idCount, uint32_t durationMs);
void engineStopPwmSim();
bool enginePwmSimActive();
int enginePwmSimMinute();
uint32_t enginePwmSimLeftMs();
