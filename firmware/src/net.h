#pragma once

#include <Arduino.h>

void netBegin();
void netLoop();
void netConnectSta();
bool netConnected();
String netStaIp();
const String &netApName();
/** Má vlastní síť desky heslo? (domácí Wi‑Fi nastavená a heslo aspoň 8 znaků) */
bool netApSecured();
/** Po změně hesel znovu spustí síť desky se správným heslem. */
void netApRefresh();
void netApplyTz();  // časové pásmo z nastavení (gCfg.tz) — hned po uložení i po startu
