#pragma once
// PWM (LEDC) po kanálech pro jádro Arduino-ESP32 2.x i 3.x.
// Jádro 3.x zrušilo ledcSetup/ledcAttachPin/ledcDetachPin a ledcWrite/ledcWriteTone
// tam berou pin, ne kanál. ESP OS si kanály přiděluje sám (engine.cpp, motion.cpp),
// proto tu zůstává kanálové API: pwmSetup → pwmAttach → pwmWrite/pwmTone → pwmDetach.
#include <Arduino.h>

#if ESP_ARDUINO_VERSION_MAJOR >= 3

struct PwmChan {
  uint32_t freq = 0;
  uint8_t res = 0;
  int8_t pin = -1;  // poslední připojený pin (pro tón)
};
inline PwmChan gPwmChan[16];

// Jen zapamatuje frekvenci a rozlišení; časovač přidělí jádro až při připojení pinu.
inline uint32_t pwmSetup(uint8_t ch, uint32_t freq, uint8_t res) {
  if (ch >= 16 || !freq || !res) return 0;
  gPwmChan[ch].freq = freq;
  gPwmChan[ch].res = res;
  return freq;
}

inline bool pwmAttach(uint8_t pin, uint8_t ch) {
  if (ch >= 16 || !gPwmChan[ch].freq) return false;
  // Na 3.x kanály se stejnou frekvencí a rozlišením sdílí časovač; jiné dostanou volný.
  if (!ledcAttachChannel(pin, gPwmChan[ch].freq, gPwmChan[ch].res, ch)) return false;
  gPwmChan[ch].pin = pin;
  return true;
}

inline void pwmDetach(uint8_t pin) {
  ledcDetach(pin);
  for (auto &c : gPwmChan) if (c.pin == (int8_t)pin) c.pin = -1;
}

inline void pwmWrite(uint8_t ch, uint32_t duty) { ledcWriteChannel(ch, duty); }

inline void pwmTone(uint8_t ch, uint32_t freq) {
  if (ch < 16 && gPwmChan[ch].pin >= 0) ledcWriteTone(gPwmChan[ch].pin, freq);
}

#else  // jádro 2.x

inline uint32_t pwmSetup(uint8_t ch, uint32_t freq, uint8_t res) { return ledcSetup(ch, freq, res); }
inline bool pwmAttach(uint8_t pin, uint8_t ch) {
  ledcAttachPin(pin, ch);
  return true;
}
inline void pwmDetach(uint8_t pin) { ledcDetachPin(pin); }
inline void pwmWrite(uint8_t ch, uint32_t duty) { ledcWrite(ch, duty); }
inline void pwmTone(uint8_t ch, uint32_t freq) { ledcWriteTone(ch, freq); }

#endif
