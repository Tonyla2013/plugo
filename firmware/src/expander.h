#pragma once

#include "config.h"

void expanderRebind();
void expanderWrite(const Block &exp, int channel, bool logicalOn, bool activeLow);
bool expanderRead(const Block &exp, int channel);