#pragma once

#include "config.h"

void expanderRebind();
void expanderWrite(const Block &exp, int channel, bool logicalOn, bool activeLow);
void expanderCommit();
void expanderOffNow(const String &expId, int channel, bool activeLow);  // vypni podle dosavadního zapojení (i smazaného expandéru)        // zapíše změny do čipů (konec kroku automatiky)
extern bool deferExpander;    // během výpočtu kroku se jen počítá, zápis až v expanderCommit()
bool expanderRead(const Block &exp, int channel);