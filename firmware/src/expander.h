#pragma once

#include "config.h"

void expanderRebind();
void expanderWrite(const Block &exp, int channel, bool logicalOn, bool activeLow);
void expanderCommit();        // zapíše změny do čipů (konec kroku automatiky)
extern bool deferExpander;    // během výpočtu kroku se jen počítá, zápis až v expanderCommit()
bool expanderRead(const Block &exp, int channel);