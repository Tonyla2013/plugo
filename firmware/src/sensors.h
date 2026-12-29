#pragma once

#include "config.h"

void sensorsRebind();
// true, dokud BH1750 měří — na sběrnici I2C se nemá nic posílat (displej počká)
bool sensorsI2cQuiet();
void sensorsSetWater(float celsius, bool valid);
void sensorsPoll(uint32_t now);
bool sensorsRead(const Block &block, float &value, bool &valid, float &extra, bool &hasExtra);
const char *sensorUnit(const Block &block);
void sensorsPaint(const Block &disp, const String *lines, int count);
// OLED návrhář: vymaž → kresli text (x,y v px, velikost 1–4) → odešli na displej.
void sensorsOledClear();
void sensorsOledText(int x, int y, int size, const String &text);
void sensorsOledFlush(const Block &disp);
void sensorsPaintLayout(const Block &disp, const String *texts, const int *xs, const int *ys, const int *ws, const int *pages, int n);
bool sensorsRtcSecond(int &sod);
void sensorsRtcSync(int sod);  // seřídit DS3231 podle NTP
bool sensorsBinaryRead(const Block &b, bool &on);
bool sensorsAnalogRead(const Block &b, float &value, bool &valid);
int sensorsI2cProbe(int sda, int scl, uint8_t *out, int maxOut, int &lvSda, int &lvScl);
int sensorsI2cScan(int sda, int scl, uint8_t *out, int maxOut, int &usedSda, int &usedScl);
