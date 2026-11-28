#pragma once

#include "config.h"

#include <Arduino.h>

/** Paint display block from text lines. Graceful no-op if HW missing. */
void displayDrvPaint(const Block &disp, const String *lines, int count);

/** Optional: release resources when config changes. */
void displayDrvReset();
