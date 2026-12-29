#pragma once
// v3.1: pohyb — servo, roleta, motory. Engine volá tyto funkce; stav (poloha)
// přežije uložení nastavení, dokud se nezmění piny.
#include <Arduino.h>
#include "config.h"

void motionHold();                        // před přestavbou PWM: zastav servo úlohu (motionRebind ji pustí)
void motionRebind(const int *ledcFreq8);   // ledcFreq8[c] = frekvence obsazeného kanálu, 0 = volný
void motionFast(uint32_t now);            // volá se v každé smyčce — plynulý pohyb
void motionTick(uint32_t now);            // po automatizacích — rozhodne cíl
void motionAction(const Block &b, const Act &a);
float motionPos(const String &id);        // poloha 0–100 %
bool motionMoving(const String &id);
float motionTarget(const String &id);
// krokový motor
void stepRebind();                      // po buzzRebind
bool stepHomed(const String &id);       // ví, kde je
int stepHoming(const String &id);       // 1 hledá nulu, −1 nenašel koncák, 0 nic
// bzučák
void buzzRebind();                      // po motionRebind (sdílí kanály LEDC)
void buzzFast(uint32_t now);
void buzzTick(uint32_t now);
void buzzRequest(const String &id);     // automatizace „zapni“ v tomto ticku
void buzzSilence(const String &id);     // automatizace „ticho“ v tomto ticku (přebije „zapni“)
bool buzzActive(const String &id);
bool buzzTest(const String &id);     // kam právě jede (0–100 %)
// Impulzní spínač (digital_out s pulseMs): automatizace žádá „zapni“ → cvakne jen na náběžné hraně.
void motionPulseRequest(const String &id);
bool motionPulseActive(const String &id);
// Příkaz z webu (tlačítka na kartě). Vrací false, když prvek příkaz nezná.
bool motionCommand(const String &id, const String &cmd, float value, String &err);
