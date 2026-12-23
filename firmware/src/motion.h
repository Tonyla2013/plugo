#pragma once
// v3.1: pohyb — servo, roleta, motory. Engine volá tyto funkce; stav (poloha)
// přežije uložení nastavení, dokud se nezmění piny.
#include <Arduino.h>
#include "config.h"

void motionRebind(const int *ledcFreq8);   // ledcFreq8[c] = frekvence obsazeného kanálu, 0 = volný
void motionFast(uint32_t now);            // volá se v každé smyčce — plynulý pohyb
void motionTick(uint32_t now);            // po automatizacích — rozhodne cíl
void motionAction(const Block &b, const Act &a);
float motionPos(const String &id);        // poloha 0–100 %
bool motionMoving(const String &id);
float motionTarget(const String &id);     // kam právě jede (0–100 %)
// Impulzní spínač (digital_out s pulseMs): automatizace žádá „zapni“ → cvakne jen na náběžné hraně.
void motionPulseRequest(const String &id);
bool motionPulseActive(const String &id);
// Příkaz z webu (tlačítka na kartě). Vrací false, když prvek příkaz nezná.
bool motionCommand(const String &id, const String &cmd, float value, String &err);
