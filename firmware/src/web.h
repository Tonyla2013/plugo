#pragma once

void webBegin();
void webLoop();
// Zámek sdíleného stavu: web běží ve vlastním vlákně, hlavní smyčka (automatika) ho drží po dobu průchodu.
void stateLock();
void stateUnlock();
