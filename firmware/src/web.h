#pragma once
#include <Arduino.h>

void webBegin();
void webLoop();
// Zámek sdíleného stavu: web běží ve vlastním vlákně, hlavní smyčka (automatika) ho drží po dobu průchodu.
void stateLock();
void stateUnlock();
bool webPinCheck(const String &pin);
bool webHostAllowed(const String &hostHeader);
bool webOriginAllowed(const String &origin);
void webReady();  // konec startu: web smí sahat na stav  // WebSocket: jen soukromé IP / místní jména  // IP, jednoslovné jméno, .local/.lan… (ne cizí doména)
