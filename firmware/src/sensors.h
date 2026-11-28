#pragma once

#include "config.h"

void sensorsRebind();
void sensorsSetWater(float celsius, bool valid);
void sensorsPoll(uint32_t now);
bool sensorsRead(const Block &block, float &value, bool &valid, float &extra, bool &hasExtra);
const char *sensorUnit(const Block &block);
void sensorsPaint(const Block &disp, const String *lines, int count);
bool sensorsRtcSecond(int &sod);
