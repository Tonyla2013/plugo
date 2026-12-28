#pragma once

#include <Arduino.h>

#include "config.h"

// v3: upozornění na mobil (ntfy.sh, Telegram, webhook).
// Engine volá notifyEdge() každý tick pro každý blok „notify“;
// při přechodu vypnuto → zapnuto se pošle zpráva (s ochranou proti spamu).
void notifyForgetStale();  // po změně návrhu uvolní místa po smazaných kartách
void notifyEdge(const Block &b, bool on, const String &valueText, const String &timeText);
// Okamžité odeslání (tlačítko „Poslat zkušební zprávu“). Vrací false, když nejde poslat.
bool notifyBusy();  // už běží 2 odesílání — další počká
bool notifySendNow(const Block &b, const String &text);
// Kolik zpráv odešlo / naposledy výsledek — pro UI.
int notifySentCount(const String &id);
int notifyLastCode(const String &id);
