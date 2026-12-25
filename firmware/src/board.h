#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

/* v3.2 — PROFIL DESKY
 * Jeden firmware zdroj pro ESP32, ESP32-S2, ESP32-S3 a ESP32-C3. Co se liší podle čipu
 * (volné piny, piny jen pro vstup, analog, barevná LED, počet PWM kanálů), je tady.
 * Stejné tabulky má shared/logic.mjs (BOARDS) — drž je v souladu. */

const char *boardId();          // "esp32" | "esp32s2" | "esp32s3" | "esp32c3"
const char *boardChipName();    // „ESP32-S3“ …
bool boardPinOk(int pin);       // dá se použít (není flash, USB, UART0, boot)
bool boardPinInputOnly(int pin);  // umí jen vstup (ESP32 34–39, S2 46)
bool boardPinAnalog(int pin);   // ADC1 (funguje i se zapnutou Wi-Fi)
bool boardRgbPinOk(int pin);    // barevná LED na desce (WS2812)
int boardRgbDefault();          // výchozí pin barevné LED, −1 = deska ji nemá
int boardLedcChannels();        // kolik je PWM kanálů (LEDC)
String boardPinsText();         // „1–18, 21, 38–42, 47“ pro chybové hlášky
bool boardHasOtaSlot();         // je druhé místo na program (aktualizace přes Wi‑Fi)? false = rozdělení „víc místa“
void boardCapacity(JsonObject out);  // RAM, úložiště, program — pro ukazatel kapacity

/* Rychlý zápis/čtení GPIO bez volání knihovny (bezpečné v přerušení). */
#include "soc/gpio_reg.h"
#include "soc/soc_caps.h"
static inline void IRAM_ATTR boardGpioWrite(int pin, bool hi) {
#if SOC_GPIO_PIN_COUNT > 32
  if (pin >= 32) {
    REG_WRITE(hi ? GPIO_OUT1_W1TS_REG : GPIO_OUT1_W1TC_REG, 1UL << (pin - 32));
    return;
  }
#endif
  REG_WRITE(hi ? GPIO_OUT_W1TS_REG : GPIO_OUT_W1TC_REG, 1UL << pin);
}
static inline int IRAM_ATTR boardGpioRead(int pin) {
#if SOC_GPIO_PIN_COUNT > 32
  if (pin >= 32) return (REG_READ(GPIO_IN1_REG) >> (pin - 32)) & 1;
#endif
  return (REG_READ(GPIO_IN_REG) >> pin) & 1;
}
