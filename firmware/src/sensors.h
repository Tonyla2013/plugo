#pragma once

#include "config.h"

void sensorsRebind();
void sensorsSetWater(float celsius, bool valid);
void sensorsPoll(uint32_t now);
bool sensorsRead(const Block &block, float &value, bool &valid, float &extra, bool &hasExtra);
const char *sensorUnit(const Block &block);
void sensorsPaint(const Block &disp, const String *lines, int count);
void sensorsPaintLayout(const Block &disp, const String *texts, const int *xs, const int *ys, const int *ws, const int *pages, int n);
bool sensorsRtcSecond(int &sod);
bool sensorsBinaryRead(const Block &b, bool &on);
bool sensorsAnalogRead(const Block &b, float &value, bool &valid);
int sensorsI2cScan(int sda, int scl, uint8_t *out, int maxOut, int &usedSda, int &usedScl);
