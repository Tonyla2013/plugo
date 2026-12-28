#pragma once
#include <Arduino.h>

void webBegin();
void webLoop();
// Zámek sdíleného stavu: web běží ve vlastním vlákně, hlavní smyčka (automatika) ho drží po dobu průchodu.
void stateLock();
void stateUnlock();
bool webHostAllowed(const String &hostHeader);  // IP, jednoslovné jméno, .local/.lan… (ne cizí doména)
