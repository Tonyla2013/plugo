#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"

/* v3.3 — ZÁZNAMY (LOGY) ČIDEL DO PAMĚTI FLASH
 * Každé čidlo si může nechat ukládat hodnotu (průměr za interval) na dobu, kterou zvolí
 * uživatel. Soubor /log/<id>.bin je kruh pevné velikosti: nejstarší záznamy se přepisují,
 * soubor nikdy neroste. Zápis do flash jde po dávkách (max 16 záznamů nebo 1 h), ať se
 * paměť zbytečně neopotřebovává — po výpadku proudu se může ztratit poslední hodina.
 * Záznam potřebuje skutečný čas (Wi-Fi / NTP); bez něj se nezapisuje. */

bool datalogWanted(const Block &b);                 // má čidlo zapnutý záznam
void datalogRebind();                               // po změně nastavení: založ/změň/smaž soubory
void datalogOffer(const Block &b, float value);     // volá engine každých 10 s (NAN = bez hodnoty)
void datalogFlushAll();                             // před restartem / OTA
/** Body záznamu od času `from` (unix s, 0 = vše), nejvýš maxPts (průměrováno). */
bool datalogWriteJson(const String &id, uint32_t from, int maxPts, JsonObject out);
/** Projde všechny záznamy od nejstaršího (pro CSV). Vrací false, když záznam není. */
bool datalogEach(const String &id, void (*fn)(uint32_t t, float v, void *ctx), void *ctx);
bool datalogClear(const String &id);
// Kousek záznamu od pozice pos (0 = nejstarší): vrací počet, 0 = konec. Volat pod zámkem stavu;
// mezi kousky se zámek může pustit (soubor se mezitím zavře, nic nezůstává otevřené).
int datalogSlice(const String &id, uint32_t pos, uint32_t *t, float *v, int max);
void datalogStats(JsonObject out);                  // místo: celkem, obsazeno, logy
