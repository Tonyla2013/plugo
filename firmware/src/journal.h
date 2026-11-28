#pragma once

#include <ArduinoJson.h>

void journalInit();
void journalPush(const char *type, const char *msg);
void journalWriteJson(JsonArray arr, int maxItems = 40);
void journalPersist();
void journalLoop();