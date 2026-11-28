#pragma once

#include <ArduinoJson.h>
#include "config.h"

void engineBegin();
void engineTick();
void engineNoteConfig();
void engineWriteState(JsonObject blocks);
int engineSecondOfDay();
const char *engineTimeSource();
void engineSetManualTime(int secondOfDay);
bool engineUseNetworkTime();
void engineStartPwmSim(const String *ids, int idCount, uint32_t durationMs);
void engineStopPwmSim();
bool enginePwmSimActive();
int enginePwmSimMinute();
uint32_t enginePwmSimLeftMs();
