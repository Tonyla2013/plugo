#pragma once

#include <Arduino.h>

void netBegin();
void netLoop();
void netConnectSta();
bool netConnected();
String netStaIp();
const String &netApName();
