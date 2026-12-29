#include "engine.h"
#include "lang.h"
#include "notify.h"

#include "app.h"
#include "sensors.h"
#include "journal.h"
#include "ws.h"

#include "doser.h"
#include "motion.h"
#include "expander.h"
#include "daylight.h"
#include "board.h"
#include "datalog.h"
#include "pwm_compat.h"

#include <Arduino.h>
#include <new>
#include <Adafruit_NeoPixel.h>
#include <DallasTemperature.h>
#include <OneWire.h>
#include <math.h>

// Vestavěná WS2812 je ADRESOVATELNÁ LED (NeoPixel), ne tři PWM diody.
// Ovládáme ji jako na fórech/Adafruit NeoPixel: strip.setPixelColor(adresa, barva)
// + strip.show(). Výchozí pin je fyzické GPIO 48 (DevKitC-1 v1.0 / klony),
// volitelně GPIO 38 (v1.1). Záměrně NE makro RGB_BUILTIN — to je zakódované jako
// (actual_pin + SOC_GPIO_PIN_COUNT) a při špatné hodnotě LED tiše mlčí.
static int gBoardRgbPin = -1;  // pin barevné LED desky (podle čipu, z configu)

static Adafruit_NeoPixel *gStrip = nullptr;  // vlastní strip objekt pro adresaci
static int gStripPin = -1;
static int gStripCount = 0;
// Knihovna drží jen jeden pásek najednou. Dřív ho sdílely karty RGB LED desky i LED pásku:
// barva desky šla na pásek a u dvou pásků se objekt 20× za sekundu mazal a znovu zakládal.
// Teď pásek patří jedné kartě (LED pásek má přednost), ostatní se nezapisují.
static String gStripOwner;
static bool boardRgbReady = false;

// Per-pixel framebuffer: když akce/rule nastaví jednu adresu, ostatní pixely
// si drží poslední barvu (nevygumujeme je). Reset jen při změně HW (ensureStrip).
static uint8_t gFb[64][3];

// Cache posledního ukázaného stavu, ať nevoláme show() zbytečně každý tick.
static int lastShownIdx = -2;
static bool lastShownAll = false;
static int lastShownR = -1;
static int lastShownG = -1;
static int lastShownB = -1;
static int lastShownBri = -1;

static bool isBoardRgbPin(int pin) { return pin >= 0 && pin == gBoardRgbPin; }

static void boardRgbResetCache() {
  lastShownIdx = -2;
  lastShownAll = false;
  lastShownR = lastShownG = lastShownB = -1;
  lastShownBri = -1;
}

// Vytvoř / přenastav strip podle pinu a počtu pixelů (jen při změně HW).
static void ensureStrip(int pin, int count, uint16_t order = NEO_GRB + NEO_KHZ800) {
  if (count < 1) count = 1;
  if (count > 64) count = 64;
  static uint16_t lastOrder = 0;
  if (gStrip && gStripPin == pin && gStripCount == count && lastOrder == order) return;
  if (gStrip) {
    delete gStrip;
    gStrip = nullptr;
  }
  gStripPin = pin;
  gStripCount = count;
  lastOrder = order;
  gStrip = new Adafruit_NeoPixel(count, pin, order);
  gStrip->begin();
  gStrip->clear();
  gStrip->show();
  boardRgbReady = true;
  for (int i = 0; i < 64; i++) gFb[i][0] = gFb[i][1] = gFb[i][2] = 0;
  boardRgbResetCache();
}

static void destroyStrip() {
  if (gStrip) {
    gStrip->clear();
    gStrip->show();
    delete gStrip;
    gStrip = nullptr;
  }
  gStripPin = -1;
  gStripCount = 0;
  boardRgbReady = false;
  boardRgbResetCache();
}

enum LiveFlag : uint8_t {
  HasOut = 1,
  HasTemp = 2,
  HasOutput = 4,
  HasManual = 8,
  HasRgb = 16
};

struct Live {
  String id;
  float out;
  float temp;
  bool output;
  bool valid;
  bool manual;
  uint8_t flags;
  float extra;
  bool hasExtra;
  uint8_t rgbR;
  uint8_t rgbG;
  uint8_t rgbB;
};

struct ThermoMem {
  String id;
  bool on;
  int fails;
  bool have;
};

struct Bus {
  int pin;
  OneWire *wire;
  DallasTemperature *sensor;
  bool waiting;
  uint32_t requestedAt;
  float temp;
  bool valid;
  int fails;
};

struct PwmBind {
  int pin;
  int freq;
  int channel;
};

// Na haldě, ne ve statické RAM — viz poznámka u ring v journal.cpp (ESP32-S2, jádro 3.x).
static Live (&lives)[32] = *new Live[1][32]();
static void historyTick(uint32_t now);
static void eventsTick(uint32_t now);
static int liveCount = 0;
static ThermoMem (&thermos)[32] = *new ThermoMem[1][32]();
static int thermoCount = 0;
static Bus buses[4];
static int busCount = 0;
static PwmBind bound[16];
static int boundCount = 0;
static int lastDuty[64];
static int lastLevel[64];
static bool levelKnown[64];
static float pwmTarget[64];
static float pwmCurrent[64];
static float pwmFadeFrom[64];
static uint32_t pwmFadeStart[64];
static int pwmFadeMs[64];
static int pwmFadeStep[64];
static int pwmFadeStepMs[64];
static uint32_t pwmFadeLastStep[64];
static bool pwmFadeActive[64];
static bool pwmFadeStepped[64];
static String hwSig;
static bool kick = true;
static uint32_t lastTick = 0;

enum class ClockSource : uint8_t { None, Manual, Ntp, Rtc };
static ClockSource clockSource = ClockSource::None;
static int32_t clockBaseSod = 0;
static uint32_t clockBaseMs = 0;

struct PwmSim {
  bool active = false;
  uint32_t startedMs = 0;
  uint32_t durationMs = 30000;
  String ids[12];
  int idCount = 0;
} pwmSim;

static bool ntpReady() { return time(nullptr) > 1700000000; }

static bool pwmSimIncludes(const String &id) {
  if (!pwmSim.active) return false;
  for (int i = 0; i < pwmSim.idCount; i++) {
    if (pwmSim.ids[i] == id) return true;
  }
  return false;
}

void engineStopPwmSim() {
  pwmSim.active = false;
  pwmSim.idCount = 0;
}

void engineStartPwmSim(const String *ids, int idCount, uint32_t durationMs) {
  if (!ids || idCount <= 0 || durationMs < 5000) {
    engineStopPwmSim();
    return;
  }
  pwmSim.active = true;
  pwmSim.startedMs = millis();
  pwmSim.durationMs = durationMs;
  pwmSim.idCount = idCount > 12 ? 12 : idCount;
  for (int i = 0; i < pwmSim.idCount; i++) pwmSim.ids[i] = ids[i];
  kick = true;
}

bool enginePwmSimActive() { return pwmSim.active; }

int enginePwmSimMinute() {
  if (!pwmSim.active || pwmSim.durationMs == 0) return 0;
  uint32_t elapsed = millis() - pwmSim.startedMs;
  if (elapsed >= pwmSim.durationMs) return 1439;
  int m = (int)(((float)elapsed / (float)pwmSim.durationMs) * 1440.0f);
  if (m < 0) m = 0;
  if (m > 1439) m = 1439;
  return m;
}

uint32_t enginePwmSimLeftMs() {
  if (!pwmSim.active) return 0;
  uint32_t elapsed = millis() - pwmSim.startedMs;
  if (elapsed >= pwmSim.durationMs) return 0;
  return pwmSim.durationMs - elapsed;
}

int engineSecondOfDay() {
  if (clockSource == ClockSource::Manual) {
    int32_t sod = clockBaseSod + (int32_t)((millis() - clockBaseMs) / 1000);
    sod %= 86400;
    if (sod < 0) sod += 86400;
    return (int)sod;
  }
  // Čas z internetu má přednost; DS3231 je záloha bez sítě a podle NTP se seřizuje (dřív
  // mělo přednost DS3231 a nikdy se neseřídilo — rozjeté nebo nenastavené hodiny platily navždy).
  if (ntpReady()) {
    clockSource = ClockSource::Ntp;
    time_t now = time(nullptr);
    struct tm ti;
    localtime_r(&now, &ti);
    int sod = ti.tm_hour * 3600 + ti.tm_min * 60 + ti.tm_sec;
    static uint32_t lastRtcSync = 0;
    static bool synced = false;
    if (!synced || millis() - lastRtcSync > 3600000UL) {
      synced = true;
      lastRtcSync = millis();
      sensorsRtcSync(sod);
    }
    return sod;
  }
  int rtcSod = 0;
  if (sensorsRtcSecond(rtcSod)) {
    clockSource = ClockSource::Rtc;
    return rtcSod;
  }
  return -1;
}

const char *engineTimeSource() {
  if (clockSource == ClockSource::Manual) return "manual";
  if (clockSource == ClockSource::Rtc) return "rtc";
  if (clockSource == ClockSource::Ntp || ntpReady()) return "ntp";
  return "none";
}

void engineSetManualTime(int secondOfDay) {
  int sod = secondOfDay % 86400;
  if (sod < 0) sod += 86400;
  clockSource = ClockSource::Manual;
  clockBaseSod = sod;
  clockBaseMs = millis();
}

bool engineUseNetworkTime() {
  if (!ntpReady()) return false;
  clockSource = ClockSource::Ntp;
  return true;
}

static float clampRange(float v, float lo, float hi) {
  if (hi < lo) {
    float swap = lo;
    lo = hi;
    hi = swap;
  }
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static bool boardRgbEffectAnimated(const String &fx) {
  return fx == "blink" || fx == "breathe";
}

// Zapiš barvu na konkrétní ADRESU (pixelIndex) stejně jako NeoPixel knihovna:
// setBrightness() + setPixelColor(adresa, Color(r,g,b)) + show().
static void writeBoardRgbStrip(const Block &cfg, uint8_t r, uint8_t g, uint8_t b, int brightness, bool allowCache) {
  if (!gStrip) return;
  int bri = (int)(clampRange((float)brightness, 0, 100) * 255.0f / 100.0f + 0.5f);
  int idx = (int)clampRange((float)cfg.pixelIndex, 0, (float)(gStripCount - 1));
  bool all = cfg.rgbAll;
  if (allowCache && lastShownR == (int)r && lastShownG == (int)g && lastShownB == (int)b &&
      lastShownBri == bri && lastShownIdx == idx && lastShownAll == all) {
    return;
  }
  lastShownR = r;
  lastShownG = g;
  lastShownB = b;
  lastShownBri = bri;
  lastShownIdx = idx;
  lastShownAll = all;
  // Zapiš barvu jen na cílovou adresu (nebo na všechny u rgbAll) do framebufferu.
  // Ostatní pixely zůstanou, jak byly — nevygumujeme je každý tick.
  if (all) {
    for (int i = 0; i < gStripCount; i++) {
      gFb[i][0] = r;
      gFb[i][1] = g;
      gFb[i][2] = b;
    }
  } else {
    gFb[idx][0] = r;
    gFb[idx][1] = g;
    gFb[idx][2] = b;
  }
  gStrip->setBrightness((uint8_t)bri);
  for (int i = 0; i < gStripCount; i++) gStrip->setPixelColor(i, gFb[i][0], gFb[i][1], gFb[i][2]);
  gStrip->show();
}

static void boardRgbIdleUnlessConfigured() {
  bool have = false;
  for (auto &b : gCfg.blocks) {
    if (b.id == gStripOwner && (b.kind == Kind::BoardRgb || b.kind == Kind::PixelStrip)) {
      have = true;
      break;
    }
  }
  if (!have && gStrip) {
    boardRgbResetCache();
    gStrip->clear();
    gStrip->show();
  }
}

static bool boardRgbNeedsFastTick() {
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::BoardRgb && b.kind != Kind::PixelStrip) continue;  // animace pásku taky 25 Hz
    const String &fx = b.rgbEffect.length() ? b.rgbEffect : "solid";
    if (boardRgbEffectAnimated(fx)) return true;
  }
  return false;
}

static void boardRgbEffectOut(const Block &b, uint8_t inR, uint8_t inG, uint8_t inB, uint32_t nowMs, uint8_t &outR, uint8_t &outG, uint8_t &outB) {
  const String &fx = b.rgbEffect.length() ? b.rgbEffect : "solid";
  if (fx == "off") {
    outR = outG = outB = 0;
    return;
  }
  if (fx == "blink") {
    int period = b.rgbBlinkMs < 100 ? 500 : b.rgbBlinkMs;
    bool on = ((nowMs / (uint32_t)period) % 2) == 0;
    if (!on) {
      outR = outG = outB = 0;
      return;
    }
    outR = inR;
    outG = inG;
    outB = inB;
    return;
  }
  if (fx == "breathe") {
    int half = b.rgbBlinkMs < 100 ? 500 : b.rgbBlinkMs;
    uint32_t period = (uint32_t)half * 2;
    float phase = period ? (float)(nowMs % period) / (float)period : 0.0f;
    float scale = 0.5f + 0.5f * sinf(phase * 6.28318530718f);
    outR = (uint8_t)(inR * scale + 0.5f);
    outG = (uint8_t)(inG * scale + 0.5f);
    outB = (uint8_t)(inB * scale + 0.5f);
    return;
  }
  outR = inR;
  outG = inG;
  outB = inB;
}

static float curveAt(const std::vector<Point> &points, float minute) {
  if (points.empty()) return 0;
  if (minute <= points.front().t) return points.front().v;
  if (minute >= points.back().t) return points.back().v;
  for (size_t i = 0; i + 1 < points.size(); i++) {
    const Point &a = points[i];
    const Point &b = points[i + 1];
    if (minute >= a.t && minute <= b.t) {
      float span = (float)(b.t - a.t);
      if (span <= 0) return b.v;
      float k = (minute - a.t) / span;
      return a.v + (b.v - a.v) * k;
    }
  }
  return points.back().v;
}

static bool inWindow(int minute, int start, int end) {
  int m = ((minute % 1440) + 1440) % 1440;
  int s = ((start % 1440) + 1440) % 1440;
  int e = ((end % 1440) + 1440) % 1440;
  if (s == e) return false;
  if (s < e) return m >= s && m < e;
  return m >= s || m < e;
}

static int weekdayMon0() {
  time_t t = time(nullptr);
  if (t < 100000) return -1;
  struct tm ti;
  localtime_r(&t, &ti);
  return (ti.tm_wday + 6) % 7;
}

static bool weekdayOk(int mask, int dow) {
  if (mask == 0 || mask == 127) return true;
  if (dow < 0) return true;
  return (mask & (1 << dow)) != 0;
}

static bool scheduleOn(const std::vector<Window> &windows, int minute, int weekdays = 127) {
  if (!weekdayOk(weekdays, weekdayMon0())) return false;
  for (auto &w : windows) if (inWindow(minute, w.start, w.end)) return true;
  return false;
}

static float mapRange(float x, float inMin, float inMax, float outMin, float outMax) {
  if (!(inMax > inMin)) return outMin;
  if (x <= inMin) return outMin;
  if (x >= inMax) return outMax;
  return outMin + (outMax - outMin) * ((x - inMin) / (inMax - inMin));
}

static bool thermostatNext(bool outputOn, float temp, float target, float hysteresis, const String &mode, float tmin, float tmax) {
  float lo = tmin;
  float hi = tmax;
  if (hi < lo) {
    float swap = lo;
    lo = hi;
    hi = swap;
  }
  float t = target;
  if (t < lo) t = lo;
  if (t > hi) t = hi;
  float h = hysteresis < 0 ? 0 : hysteresis;
  bool on = outputOn;
  if (mode == "cool") {
    if (temp >= t + h) on = true;
    else if (temp <= t - h) on = false;
    if (temp <= lo) on = false;
  } else {
    if (temp <= t - h) on = true;
    else if (temp >= t + h) on = false;
    if (temp >= hi) on = false;
  }
  return on;
}

static void clearBuses() {
  for (int i = 0; i < busCount; i++) {
    delete buses[i].sensor;
    delete buses[i].wire;
    buses[i].sensor = nullptr;
    buses[i].wire = nullptr;
  }
  busCount = 0;
}

static void releaseAll() {
  for (int i = 0; i < boundCount; i++) {
    if (isBoardRgbPin(bound[i].pin)) continue;
    pwmDetach(bound[i].pin);
  }
  boundCount = 0;
  // Spínací výstupy (relé), které v novém návrhu zůstávají na stejném pinu,
  // nepouštěj — jinak relé při každém přidání/odebrání prvku cvakne.
  bool keep[64] = {false};
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::DigitalOut && b.kind != Kind::DigitalSchedule) continue;
    if (b.expanderId.length() || b.pin < 0 || b.pin > 48) continue;
    keep[b.pin] = true;
  }
  for (auto &b : gCfg.blocks) {
    if (b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule) continue;
    if (b.pin >= 0 && b.pin < 64) keep[b.pin] = false;
    if (b.pin2 >= 0 && b.pin2 < 64) keep[b.pin2] = false;
  }
  for (int i = 0; i < 64; i++) {
    if (keep[i] && levelKnown[i] && lastLevel[i] >= 0) {
      lastDuty[i] = -1;
      continue;
    }
    if (levelKnown[i]) pinMode(i, INPUT);
    levelKnown[i] = false;
    lastDuty[i] = -1;
    lastLevel[i] = -1;
  }
  clearBuses();
}

static String signature() {
  String s;
  for (auto &b : gCfg.blocks) {
    s += b.id;
    s += ':';
    s += (int)b.kind;
    s += ':';
    s += b.pin;
    s += ':';
    s += b.freq;
    s += ':';
    s += b.source;
    s += ':';
    s += b.pin2;
    s += ':';
    s += b.pixelCount;
    // vše, co mění zapojení: bez toho se změna projevila až po restartu (a čerpadlo mohlo zůstat sepnuté)
    if (b.kind == Kind::Rule || b.kind == Kind::Schedule || b.kind == Kind::Notify || b.kind == Kind::PwmGroup) { s += ';'; continue; }
    s += ':'; s += b.pin3; s += ':'; s += b.pin4;
    s += ':'; s += (int)b.activeLow; s += ':'; s += (int)b.invert; s += ':'; s += (int)b.passive;
    s += ':'; s += b.expanderId; s += ':'; s += b.channel; s += ':'; s += b.busId;
    if (b.kind == Kind::Motor) { s += ':'; s += b.mode; }
    if (b.kind == Kind::PixelStrip) { s += ':'; s += b.metric; }
    if (b.kind == Kind::Ads1115 || b.kind == Kind::I2cExpander) { s += ':'; s += (int)b.offset; }
    if (b.kind == Kind::AnalogMux || b.kind == Kind::SpiBus) {
      s += ':'; s += b.fadeMs; s += ':'; s += b.fadeStep; s += ':'; s += b.fadeStepMs; s += ':'; s += (int)b.v4; s += ':'; s += (int)b.kh;
    }
    s += ';';
  }
  return s;
}

static void setupBuses() {
  clearBuses();
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Temperature || b.source != "ds18b20" || busCount >= 4) continue;
    Bus &bus = buses[busCount++];
    bus.pin = b.pin;
    bus.wire = new OneWire(b.pin);
    bus.sensor = new DallasTemperature(bus.wire);
    bus.sensor->begin();
    bus.sensor->setWaitForConversion(false);
    bus.waiting = false;
    bus.requestedAt = 0;
    bus.temp = 0;
    bus.valid = false;
    bus.fails = 0;
  }
}

static void rebind() {
  motionHold();
  releaseAll();
  boardRgbResetCache();
  // Najdi (jediný povolený) board_rgb prvek a připrav NeoPixel strip na jeho
  // pinu a počtu pixelů. Adresaci (pixelIndex) řeší až zápis v ticku.
  const Block *rgb = nullptr;
  for (auto &b : gCfg.blocks) {
    if (b.kind == Kind::BoardRgb) {
      rgb = &b;
      break;
    }
  }
  const Block *strip = nullptr;
  for (auto &b : gCfg.blocks) {
    if (b.kind == Kind::PixelStrip && b.pin >= 0) {
      strip = &b;
      break;
    }
  }
  gStripOwner = "";
  gBoardRgbPin = -1;
  if (strip) {
    gStripOwner = strip->id;
    uint16_t order = strip->metric == "rgb" ? (NEO_RGB + NEO_KHZ800) : (NEO_GRB + NEO_KHZ800);
    ensureStrip(strip->pin, strip->pixelCount < 1 ? 1 : strip->pixelCount, order);
  } else if (rgb) {
    gBoardRgbPin = boardRgbPinOk(rgb->pin) ? rgb->pin : boardRgbDefault();
    if (gBoardRgbPin >= 0) {
      gStripOwner = rgb->id;
      ensureStrip(gBoardRgbPin, rgb->pixelCount < 1 ? 1 : rgb->pixelCount);
    }
  }
  if (!gStripOwner.length()) destroyStrip();
  const int nCh = boardLedcChannels();
  int channel = 0;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::PwmCurve && b.kind != Kind::PwmMap) continue;
    if (boundCount >= 16 || b.pin < 0 || channel >= nCh) continue;
    if (isBoardRgbPin(b.pin)) continue;
    int freq = b.freq < 100 ? 5000 : b.freq;
    if (pwmSetup(channel, freq, 12) <= 0 || !pwmAttach(b.pin, channel)) {
      Serial.printf("PWM GPIO %d nejde\n", b.pin);
      continue;
    }
    bound[boundCount++] = {b.pin, freq, channel};
    channel++;
  }
  {
    int cf[16] = {0};
    for (int i = 0; i < boundCount; i++) if (bound[i].channel >= 0 && bound[i].channel < 16) cf[bound[i].channel] = bound[i].freq;
    motionRebind(cf);
    buzzRebind();
    stepRebind();
  }
  setupBuses();
  sensorsRebind();
  doserStopChanged();
  expanderRebind();
  doserRebind();
  boardRgbIdleUnlessConfigured();
}

void engineKick() { kick = true; }

static String logSig;
static void dropStale();
void engineNoteConfig() {
  dropStale();
  {
    String ls;
    for (auto &b : gCfg.blocks) if (datalogWanted(b)) ls += b.id + ":" + b.logEvery + ":" + b.logKeep + ";";
    if (!ls.length()) ls = "-";
    if (ls != logSig) {
      logSig = ls;
      datalogRebind();
    }
  }
  String sig = signature();
  if (sig != hwSig) {
    hwSig = sig;
    rebind();
  } else {
    // HW (pin/počet pixelů) se nezměnil — jen barva/adresa/efekt. Smaž cache,
    // ať se nová barva na adrese hned ukáže, a případně zhasni odebraný prvek.
    boardRgbResetCache();
    boardRgbIdleUnlessConfigured();
  }
  kick = true;
}

static int channelOf(int pin) {
  for (int i = 0; i < boundCount; i++) if (bound[i].pin == pin) return bound[i].channel;
  return -1;
}

static const Block *findBlock(const String &id);

static void writePwmImmediate(int pin, float percent, bool invert) {
  if (isBoardRgbPin(pin)) return;
  int channel = channelOf(pin);
  if (channel < 0) return;
  float p = clampRange(percent, 0, 100);
  if (invert) p = 100.0f - p;
  int duty = (int)(p / 100.0f * 4095.0f + 0.5f);
  if (lastDuty[pin] == duty) return;
  lastDuty[pin] = duty;
  pwmWrite(channel, duty);
  pwmCurrent[pin] = percent;
}

/* Odložený zápis: engineTick nejdřív spočítá základní stav karet a teprve potom pravidla.
 * Dřív se základní stav hned zapsal na pin a pravidlo ho vzápětí přepsalo → 10× za sekundu
 * krátký impuls opačného stavu (cvakání relé, blikání PWM, zastavené krokové stmívání).
 * Teď se základní stav jen zapamatuje a zapíše až po pravidlech — a jen tam, kam pravidlo nepsalo. */
static bool deferOut = false;
static bool ruleWrote[64];
struct PendOut {
  bool dig, pwm;
  bool on, activeLow, invert;
  float pct;
  int fadeMs, fadeStep, fadeStepMs;
};
static PendOut (&pend)[64] = *new PendOut[1][64]();  // na haldě — ESP32-S2 má málo statické RAM

static void writePwm(int pin, float percent, bool invert, int fadeMs, int fadeStep = 0, int fadeStepMs = 0) {
  if (pin < 0 || pin > 63) return;
  if (deferOut) {
    PendOut &q = pend[pin];
    q.pwm = true; q.dig = false;
    q.pct = percent; q.invert = invert; q.fadeMs = fadeMs; q.fadeStep = fadeStep; q.fadeStepMs = fadeStepMs;
    return;
  }
  ruleWrote[pin] = true;
  bool useStep = fadeStep > 0 && fadeStepMs > 0;
  bool useLinear = fadeMs > 0 && !useStep;
  if ((!useStep && !useLinear) || !levelKnown[pin]) {
    pwmFadeActive[pin] = false;
    pwmCurrent[pin] = percent;
    levelKnown[pin] = true;
    writePwmImmediate(pin, percent, invert);
    return;
  }
  if (pwmFadeActive[pin] && fabsf(pwmTarget[pin] - percent) < 0.05f) {
    return; // same target — continue fade
  }
  if (fabsf(pwmCurrent[pin] - percent) < 0.05f) {
    pwmFadeActive[pin] = false;
    writePwmImmediate(pin, percent, invert);
    return;
  }
  pwmFadeFrom[pin] = pwmCurrent[pin];
  pwmTarget[pin] = percent;
  pwmFadeMs[pin] = fadeMs;
  pwmFadeStep[pin] = fadeStep;
  pwmFadeStepMs[pin] = fadeStepMs;
  pwmFadeStepped[pin] = useStep;
  pwmFadeStart[pin] = millis();
  pwmFadeLastStep[pin] = millis();
  pwmFadeActive[pin] = true;
}

static void pwmFadeTick(const Block &b) {
  int pin = b.pin;
  if (pin < 0 || pin > 63 || !pwmFadeActive[pin]) return;
  if (pwmFadeStepped[pin]) {
    uint32_t now = millis();
    uint32_t interval = (uint32_t)(pwmFadeStepMs[pin] > 0 ? pwmFadeStepMs[pin] : 200);
    uint32_t elapsed = now - pwmFadeLastStep[pin];
    uint32_t intervals = elapsed / interval;
    if (intervals == 0) return;
    pwmFadeLastStep[pin] += intervals * interval;
    float stepPct = (float)pwmFadeStep[pin] * (float)intervals;
    if (stepPct < 0.01f) stepPct = 0.01f;
    float cur = pwmCurrent[pin];
    float tgt = pwmTarget[pin];
    float next = cur;
    if (cur < tgt) next = cur + (stepPct < (tgt - cur) ? stepPct : (tgt - cur));
    else if (cur > tgt) next = cur - (stepPct < (cur - tgt) ? stepPct : (cur - tgt));
    writePwmImmediate(pin, next, b.invert);
    if (fabsf(next - tgt) < 0.05f) {
      pwmFadeActive[pin] = false;
      writePwmImmediate(pin, tgt, b.invert);
    }
    return;
  }
  uint32_t elapsed = millis() - pwmFadeStart[pin];
  float t = pwmFadeMs[pin] > 0 ? (float)elapsed / (float)pwmFadeMs[pin] : 1.0f;
  if (t >= 1.0f) {
    pwmFadeActive[pin] = false;
    writePwmImmediate(pin, pwmTarget[pin], b.invert);
    return;
  }
  float v = pwmFadeFrom[pin] + (pwmTarget[pin] - pwmFadeFrom[pin]) * t;
  writePwmImmediate(pin, v, b.invert);
}

// Spínač „vypnout sám po“: odpočet od zapnutí; po něm drží vypnuto, dokud „zapni“ nepřijde znovu.
struct AutoOffMem {
  String id;
  bool prev = false;
  bool expired = false;
  uint32_t at = 0;
  uint16_t offs = 0;
};
static AutoOffMem autoOffs[16];

static AutoOffMem *autoOffOf(const String &id, bool create) {
  for (auto &m : autoOffs) if (m.id.length() && m.id == id) return &m;
  if (!create) return nullptr;
  for (auto &m : autoOffs) {
    if (m.id.length()) continue;
    m = AutoOffMem();
    m.id = id;
    return &m;
  }
  return nullptr;
}

// „Krmení“ a denní limit chodu — oba drží výstup vypnutý.
static uint32_t feedUntil = 0;
static bool feedActive() { return feedUntil && (int32_t)(feedUntil - millis()) > 0; }
void engineFeed(int minutes) {
  if (minutes <= 0) {
    if (feedActive()) journalPush("out", L("Krmení ukončeno, vše jede dál.", "Feeding ended, everything runs again."));
    feedUntil = 0;
  } else {
    if (minutes > 120) minutes = 120;
    feedUntil = millis() + (uint32_t)minutes * 60000UL;
    if (!feedUntil) feedUntil = 1;
    String m = String(L("Krmení: zastaveno na ", "Feeding: stopped for ")) + minutes + " min.";
    journalPush("out", m.c_str());
  }
  kick = true;
}
uint32_t engineFeedLeftSec() { return feedActive() ? (feedUntil - millis() + 999) / 1000 : 0; }

struct DayMem {
  String id;
  uint32_t onMs = 0;
  bool told = false;
};
static DayMem dayMems[16];
static uint32_t dayLastMs = 0, dayStartMs = 0;
static int daySod = -1;
static DayMem *dayOf(const String &id, bool create) {
  for (auto &m : dayMems) if (m.id.length() && m.id == id) return &m;
  if (!create) return nullptr;
  for (auto &m : dayMems) {
    if (m.id.length()) continue;
    m = DayMem();
    m.id = id;
    return &m;
  }
  return nullptr;
}
static bool dayHit(const Block &b) {
  if (b.dayMaxMin <= 0 || b.pulseMs > 0 || !b.id.length()) return false;
  DayMem *m = dayOf(b.id, false);
  return m && m->onMs >= (uint32_t)b.dayMaxMin * 60000UL;
}
static bool guardOff(const Block &b) { return (b.feedPause && feedActive()) || dayHit(b); }

// IR vysílač (KY-005): nosná 38 kHz z pinu, rámec NEC (9 ms + 4,5 ms, 32 bitů, ~68 ms).
static void irMark(int pin, uint32_t us) {
  uint32_t t0 = micros();
  uint32_t k = 0;
  while (micros() - t0 < us) {
    uint32_t at = t0 + k * 26;  // perioda 26 µs ≈ 38,5 kHz, střída 1/3
    while ((int32_t)(micros() - at) < 0) {}
    digitalWrite(pin, HIGH);
    while ((int32_t)(micros() - (at + 9)) < 0) {}
    digitalWrite(pin, LOW);
    k++;
  }
  digitalWrite(pin, LOW);
}
static void irSpace(uint32_t us) { delayMicroseconds(us); }
static void irSendNec(int pin, uint16_t addr, uint8_t cmd) {
  pinMode(pin, OUTPUT);
  digitalWrite(pin, LOW);
  uint32_t data;
  if (addr <= 0xFF) data = (uint32_t)addr | ((uint32_t)(uint8_t)~addr << 8);  // NEC: adresa + negace
  else data = addr;                                                        // rozšířený NEC: 16 bitů
  data |= ((uint32_t)cmd << 16) | ((uint32_t)(uint8_t)~cmd << 24);
  irMark(pin, 9000);
  irSpace(4500);
  for (int i = 0; i < 32; i++) {
    irMark(pin, 562);
    irSpace((data >> i) & 1 ? 1687 : 562);
  }
  irMark(pin, 562);
}
static bool irPrev[49];

static void writeDigOut(const Block &b, bool logicalOn) {
  if (b.source == "ir") {
    // IR vysílač: při zapnutí (náběžná hrana) jednou pošle kód; pin jinak drží LOW (LED nesvítí)
    if (b.pin < 0 || b.pin > 48) return;
    if (logicalOn && !irPrev[b.pin]) irSendNec(b.pin, b.irAddr, b.irCmd);
    else if (!levelKnown[b.pin]) { pinMode(b.pin, OUTPUT); digitalWrite(b.pin, LOW); }
    levelKnown[b.pin] = true;
    lastLevel[b.pin] = 0;
    irPrev[b.pin] = logicalOn;
    return;
  }
  if (logicalOn && guardOff(b)) logicalOn = false;
  if (b.autoOffSec > 0 && logicalOn) {
    AutoOffMem *m = autoOffOf(b.id, false);
    if (m && m->expired) logicalOn = false;  // čas vypršel — automatizace ho nesmí znovu sepnout
  }
  if (b.expanderId.length()) {
    const Block *exp = findBlock(b.expanderId);
    if (exp && exp->kind == Kind::I2cExpander) {
      int ch = b.channel >= 0 ? b.channel : 0;
      expanderWrite(*exp, ch, logicalOn, b.activeLow);
    }
    return;
  }
  int pin = b.pin;
  if (pin < 0 || pin > 48) return;
  if (deferOut) {
    PendOut &q = pend[pin];
    q.dig = true; q.pwm = false;
    q.on = logicalOn; q.activeLow = b.activeLow;
    return;
  }
  ruleWrote[pin] = true;
  int level = (logicalOn ^ b.activeLow) ? 1 : 0;
  if (levelKnown[pin] && lastLevel[pin] == level) return;
  outPinInit(pin, level);
  levelKnown[pin] = true;
  lastLevel[pin] = level;
}

static void writeDig(int pin, bool logicalOn, bool activeLow) {
  Block b;
  b.pin = pin;
  b.activeLow = activeLow;
  b.expanderId = "";
  b.channel = -1;
  writeDigOut(b, logicalOn);
}

static int thermoIndex(const String &id) {
  for (int i = 0; i < thermoCount; i++) if (thermos[i].id == id) return i;
  if (thermoCount >= 32) return 0;
  thermos[thermoCount].id = id;
  thermos[thermoCount].on = false;
  thermos[thermoCount].fails = 0;
  thermos[thermoCount].have = false;
  return thermoCount++;
}

static bool tempOf(const Block &b, float simSeconds, float &temp, bool &valid) {
  (void)simSeconds;
  if (b.source != "ds18b20") {
    valid = false;
    temp = 0;
    return true;
  }
  for (int i = 0; i < busCount; i++) {
    if (buses[i].pin != b.pin) continue;
    if (!buses[i].valid) {
      valid = false;
      temp = 0;
      return true;
    }
    temp = buses[i].temp + b.offset;
    valid = true;
    return true;
  }
  valid = false;
  temp = 0;
  return true;
}

static bool valueOf(const Block &b, float simSeconds, float &temp, bool &valid) {
  if (b.kind == Kind::Sensor) {
    float extra = 0;
    bool hasExtra = false;
    return sensorsRead(b, temp, valid, extra, hasExtra);
  }
  if (b.kind == Kind::AnalogChannel) return sensorsAnalogRead(b, temp, valid);
  if (b.kind == Kind::BinarySensor) {
    bool on = false;
    if (!sensorsBinaryRead(b, on)) {
      valid = false;
      temp = 0;
      return false;
    }
    temp = on ? 1.0f : 0.0f;
    valid = true;
    return true;
  }
  if (b.kind == Kind::Temperature) return tempOf(b, simSeconds, temp, valid);
  temp = 0;
  valid = false;
  return false;
}

static const Block *pwmGroupParent(const String &memberId) {
  for (auto &g : gCfg.blocks) {
    if (g.kind != Kind::PwmGroup) continue;
    for (auto &mid : g.members) {
      if (mid == memberId) return &g;
    }
  }
  return nullptr;
}

static int daylightShiftMin(const Block *grp) {
  if (!grp || !grp->daylight) return 0;
  return daylightShiftMinutes(grp->lat, grp->lon);
}

static float curveAtShifted(const std::vector<Point> &points, float minute, int shiftMin) {
  if (!shiftMin) return curveAt(points, minute);
  float m = minute - (float)shiftMin;
  while (m < 0) m += 1440.0f;
  while (m >= 1440.0f) m -= 1440.0f;
  return curveAt(points, m);
}

static void applyPwmGroupMode(const Block &b, Live &lv, bool sim) {
  const Block *grp = pwmGroupParent(b.id);
  if (!grp) return;
  String mode = grp->mode.length() ? grp->mode : String("scheduled");
  if (mode == "off") {
    lv.manual = true;
    lv.out = 0;
  } else if (mode == "manual") {
    lv.manual = true;
    lv.out = clampRange(b.manualValue, 0, 100);
  } else {
    lv.manual = false;
    (void)sim;
  }
}

static const Block *findBlock(const String &id) {
  for (auto &b : gCfg.blocks) if (b.id == id) return &b;
  return nullptr;
}

static Block *findBlockMut(const String &id) {
  for (auto &b : gCfg.blocks) if (b.id == id) return &b;
  return nullptr;
}

static Live *liveById(const String &id) {
  for (int i = 0; i < liveCount; i++) if (lives[i].id == id) return &lives[i];
  return nullptr;
}

static bool readingOf(const Block &b, const Live &lv, float &n) {
  if (b.kind == Kind::Temperature || b.kind == Kind::Sensor) {
    if (!lv.valid) return false;
    n = lv.temp;
    return true;
  }
  if (b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap) {
    n = lv.out;
    return true;
  }
  if (b.kind == Kind::Rule) {
    if (!lv.valid) return false;
    n = lv.output ? 1 : 0;
    return true;
  }
  if (b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule || b.kind == Kind::Thermostat) {
    n = lv.output ? 1 : 0;
    return true;
  }
  if (b.kind == Kind::BinarySensor || b.kind == Kind::Schedule) {
    n = lv.output ? 1 : 0;
    return true;
  }
  if (b.kind == Kind::AnalogChannel) {
    if (!lv.valid) return false;
    n = lv.temp;
    return true;
  }
  if (isMotionKind(b.kind)) {
    n = lv.out;
    return true;
  }
  return false;
}

static int conditionHit(const Cond &c) {
  const Block *src = findBlock(c.id);
  Live *lv = liveById(c.id);
  if (!src || !lv) return -1;
  float n = 0;
  bool have = readingOf(*src, *lv, n);
  // „lost“ = čidlo nedává platnou hodnotu (odpojené, vadné) — hlídač výpadku
  if (c.op == "lost") return (have ? 0 : 1) ^ (c.neg ? 1 : 0);
  if (!have) return -1;
  bool hit = false;
  if (c.op == "on") hit = n > 0;
  else if (c.op == "off") hit = n <= 0;
  else if (c.op == "gt") hit = n > c.value;
  else if (c.op == "gte") hit = n >= c.value;
  else if (c.op == "lt") hit = n < c.value;
  else if (c.op == "lte") hit = n <= c.value;
  else if (c.op == "eq") hit = fabsf(n - c.value) <= 0.05f;
  else return -1;
  if (c.neg) hit = !hit;
  return hit ? 1 : 0;
}

static void applyAction(const Act &a) {
  Block *target = findBlockMut(a.id);
  Live *lv = liveById(a.id);
  if (!target || !lv) return;
  if (isMotionKind(target->kind)) {
    motionAction(*target, a);
    return;
  }
  if (target->kind == Kind::BoardRgb || target->kind == Kind::PixelStrip) {
    if (a.act == "own") return;
    // Živě přepiš pole board_rgb prvku — engine je čte každý tick (bez zápisu
    // do flash). Barvu/adresu/efekt nastaví pravidlo a UI to hned ukáže.
    target->rgbR = (int)clampRange((float)a.rgbR, 0, 255);
    target->rgbG = (int)clampRange((float)a.rgbG, 0, 255);
    target->rgbB = (int)clampRange((float)a.rgbB, 0, 255);
    int count = target->pixelCount < 1 ? 1 : (target->pixelCount > 64 ? 64 : target->pixelCount);
    target->pixelIndex = (int)clampRange((float)a.rgbAddr, 0, (float)(count - 1));
    target->rgbAll = a.rgbAll;
    if (a.rgbEffect.length()) {
      target->rgbEffect = a.rgbEffect;
      target->rgbBlinkMs = (int)clampRange((float)a.rgbBlinkMs, 100, 10000);
    }
    const String &fx = target->rgbEffect.length() ? target->rgbEffect : "solid";
    uint8_t outR, outG, outB;
    boardRgbEffectOut(*target, (uint8_t)target->rgbR, (uint8_t)target->rgbG, (uint8_t)target->rgbB, millis(), outR, outG, outB);
    lv->rgbR = outR;
    lv->rgbG = outG;
    lv->rgbB = outB;
    lv->manual = true;
    lv->flags = (uint8_t)(lv->flags | HasRgb | HasManual);
    // na pásek píše jen jeho vlastník — druhá RGB karta by přepsala jeho barvy
    if (target->id == gStripOwner) writeBoardRgbStrip(*target, outR, outG, outB, target->rgbBrightness, !boardRgbEffectAnimated(fx));
    return;
  }
  bool pwm = target->kind == Kind::PwmCurve || target->kind == Kind::PwmMap;
  bool dig = target->kind == Kind::DigitalOut || target->kind == Kind::DigitalSchedule;
  bool doser = target->kind == Kind::Doser;
  if (target->kind == Kind::DigitalOut && target->pulseMs > 0) {
    // impulz: „zapni“ / „nastav > 0“ = cvakni (jen při náběžné hraně)
    if (a.act == "on" || (a.act == "pwm" && a.value > 0)) motionPulseRequest(target->id);
    return;
  }
  if (target->kind == Kind::Buzzer) {
    if (a.act == "on" || (a.act == "pwm" && a.value > 0)) buzzRequest(target->id);
    else if (a.act == "off" || (a.act == "pwm" && a.value <= 0)) buzzSilence(target->id);
    return;
  }
  if (target->kind == Kind::Notify) {
    if (a.act == "own") return;
    lv->output = a.act == "on" || (a.act == "pwm" && a.value > 0);
    lv->flags = (uint8_t)(lv->flags | HasOutput);
    return;
  }
  if (!pwm && !dig && !doser) return;
  if (target->manual && (pwm || target->kind == Kind::DigitalSchedule)) return;
  if (a.act == "own") return;
  if (a.act == "dose" && doser) {
    float ml = a.doseMl > 0 ? a.doseMl : (a.value > 0 ? a.value : 0);
    doserRequest(target->id, ml);
    lv->output = true;
    lv->flags = (uint8_t)(lv->flags | HasOutput);
    return;
  }
  if ((a.act == "pwm" || a.act == "on" || a.act == "off") && pwm) {
    // světlo: „zapni“ = 100 %, „vypni“ = 0 % (dřív deska tyto volby u PWM ignorovala)
    float want = a.act == "on" ? 100 : a.act == "off" ? 0 : a.value;
    lv->out = (target->feedPause && feedActive()) ? 0 : clampRange(want, 0, 100);
    lv->flags = (uint8_t)(lv->flags | HasOut);
    writePwm(target->pin, lv->out, target->invert, target->fadeMs, target->fadeStep, target->fadeStepMs);
  } else if (a.act == "pwm" && dig) {
    lv->output = a.value > 0;
    lv->flags = (uint8_t)(lv->flags | HasOutput);
    writeDigOut(*target, lv->output);
  } else if ((a.act == "on" || a.act == "off") && dig) {
    lv->output = a.act == "on";
    lv->flags = (uint8_t)(lv->flags | HasOutput);
    writeDigOut(*target, lv->output);
  }
}

struct Latch {
  String id;
  bool q;
  bool prev;
  bool hasPrev;
  uint32_t t0;
  uint8_t phase;
  float acc;
  uint32_t last;
  // běžící časovač (ton/tof/tp/cycle/timeout) — kolik zbývá, ať to jde ukázat na kartě i displeji
  uint32_t runEnd;    // millis(), kdy časovač doběhne (0 = neběží)
  uint32_t runTotal;  // celá délka v ms
  uint32_t runAt;     // kdy se uzel naposledy vyhodnotil (pravidlo, které už neběží, se neukazuje)
  bool runOn;         // stav výstupu uzlu, dokud časovač běží (true = drží zapnuto, false = zapne až po doběhu)
};
// Na haldě, ne ve statické RAM — viz poznámka u ring v journal.cpp (ESP32-S2, jádro 3.x).
static Latch (&latches)[48] = *new Latch[1][48]();
static int latchCount = 0;

static Latch *latchState(const String &id) {
  for (int i = 0; i < latchCount; i++) if (latches[i].id == id) return &latches[i];
  if (latchCount >= 48) return nullptr;
  latches[latchCount].id = id;
  latches[latchCount].q = false;
  latches[latchCount].prev = false;
  latches[latchCount].hasPrev = false;
  latches[latchCount].t0 = 0;
  latches[latchCount].phase = 0;
  latches[latchCount].acc = 0;
  latches[latchCount].last = 0;
  latches[latchCount].runEnd = 0;
  latches[latchCount].runTotal = 0;
  latches[latchCount].runAt = 0;
  latches[latchCount].runOn = false;
  return &latches[latchCount++];
}

static bool blockExists(const String &id) {
  for (auto &b : gCfg.blocks) if (b.id == id) return true;
  return false;
}
// klíč „spoj:pravidlo:uzel“ žije, dokud existuje kterákoli z jeho karet
static bool keyAlive(const String &k) {
  int from = 0;
  for (;;) {
    int c = k.indexOf(':', from);
    if (blockExists(c < 0 ? k.substring(from) : k.substring(from, c))) return true;
    if (c < 0) return false;
    from = c + 1;
  }
}
/** Po změně návrhu uvolní paměť po smazaných kartách — dřív se plnila až do restartu
 *  a nová pravidla, automatické vypnutí či zprávy pak potichu nefungovaly. */
static void dropStale() {
  int w = 0;
  for (int i = 0; i < latchCount; i++) {
    if (!keyAlive(latches[i].id)) continue;
    if (w != i) latches[w] = latches[i];
    w++;
  }
  for (int i = w; i < latchCount; i++) latches[i] = Latch();
  latchCount = w;
  for (auto &m : autoOffs) if (m.id.length() && !blockExists(m.id)) m = AutoOffMem();
  for (auto &m : dayMems) if (m.id.length() && !blockExists(m.id)) m = DayMem();
  // termostaty smazaných karet: dřív zůstávaly a po 32 změnách návrhu sdílely nové karty slot 0 (jeden stav pro víc topení)
  int tw = 0;
  for (int i = 0; i < thermoCount; i++) {
    if (!blockExists(thermos[i].id)) continue;
    if (tw != i) thermos[tw] = thermos[i];
    tw++;
  }
  for (int i = tw; i < thermoCount; i++) thermos[i] = ThermoMem();
  thermoCount = tw;
  notifyForgetStale();
}

static bool *latchOf(const String &id) {
  Latch *s = latchState(id);
  return s ? &s->q : nullptr;
}

/* Běžící časovač automatizace (nejkratší zbývající, když jich běží víc).
 * kind = ton/tof/tp/cycle/timeout/ramp, on = co uzel drží, dokud časovač běží. */
struct RunTimer {
  uint32_t leftMs;
  uint32_t totalMs;
  bool on;
  String kind;
};
static bool ruleTimer(const String &ruleId, RunTimer &out) {
  uint32_t now = millis();
  String mid = ":" + ruleId + ":";
  bool found = false;
  for (int i = 0; i < latchCount; i++) {
    const Latch &l = latches[i];
    if (!l.runEnd || now - l.runAt > 3000) continue;
    int at = l.id.indexOf(mid);
    if (at <= 0) continue;
    int32_t left = (int32_t)(l.runEnd - now);
    if (left < 0) left = 0;
    if (found && (uint32_t)left >= out.leftMs) continue;
    out.leftMs = (uint32_t)left;
    out.totalMs = l.runTotal;
    out.on = l.runOn;
    out.kind = l.id.substring(0, at);
    found = true;
  }
  return found;
}

/* Časovač, který právě řídí kartu: samovypnutí spínače, nebo časovač automatizace,
 * která kartu nastavuje (u karty automatizace její vlastní). ruleId = která automatizace. */
static bool blockTimer(const Block &b, RunTimer &out, String *ruleId = nullptr) {
  if (b.kind == Kind::Rule) {
    if (ruleId) *ruleId = b.id;
    return ruleTimer(b.id, out);
  }
  if (b.kind == Kind::DigitalOut && b.autoOffSec > 0 && b.pulseMs <= 0) {
    AutoOffMem *am = autoOffOf(b.id, false);
    Live *lv = liveById(b.id);
    if (am && lv && lv->output && !am->expired) {
      uint32_t gone = millis() - am->at;
      uint32_t total = (uint32_t)b.autoOffSec * 1000UL;
      out.leftMs = gone >= total ? 0 : total - gone;
      out.totalMs = total;
      out.on = true;
      out.kind = "autooff";
      if (ruleId) *ruleId = "";
      return true;
    }
  }
  bool found = false;
  for (auto &r : gCfg.blocks) {
    if (r.kind != Kind::Rule) continue;
    bool drives = false;
    for (auto &gn : r.gNodes) if (gn.kind == "act" && gn.cardId == b.id) { drives = true; break; }
    if (!drives) continue;
    RunTimer t;
    if (!ruleTimer(r.id, t)) continue;
    if (found && t.leftMs >= out.leftMs) continue;
    out = t;
    if (ruleId) *ruleId = r.id;
    found = true;
  }
  return found;
}

/* Zbývající čas pro displej: 0:45, 12:05, 1:30h */
static String timerText(uint32_t ms) {
  uint32_t s = (ms + 999) / 1000;
  char buf[12];
  if (s >= 3600) snprintf(buf, sizeof buf, "%u:%02uh", (unsigned)(s / 3600), (unsigned)((s / 60) % 60));
  else snprintf(buf, sizeof buf, "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  return String(buf);
}

static int collectConds(const std::vector<Cond> &list, int *bits) {
  int n = 0;
  for (auto &c : list) {
    if (!c.id.length() || n >= 8) continue;
    bits[n++] = conditionHit(c);
  }
  return n;
}

static int gateLevel(const String &fn, const int *bits, int n) {
  if (n <= 0) return -1;
  if (fn == "not") return bits[0] < 0 ? -1 : (bits[0] ? 0 : 1);
  if (fn == "interlock") {
    int ones = 0;
    for (int i = 0; i < n; i++) {
      if (bits[i] < 0) return -1;
      if (bits[i]) ones++;
    }
    if (ones >= 2) return 0;
    return ones == 1 ? 1 : 0;
  }
  if (fn == "xor") {
    if (n < 2) return -1;
    int ones = 0;
    for (int i = 0; i < n; i++) {
      if (bits[i] < 0) return -1;
      if (bits[i]) ones++;
    }
    return ones % 2 ? 1 : 0;
  }
  bool isOr = fn == "or" || fn == "nor";
  int known = 0;
  int trues = 0;
  int unknowns = 0;
  for (int i = 0; i < n; i++) {
    if (bits[i] < 0) unknowns++;
    else {
      known++;
      if (bits[i]) trues++;
    }
  }
  int result = -1;
  if (known > 0) {
    if (isOr) {
      if (trues > 0) result = 1;
      else if (unknowns == 0) result = 0;
    } else if (unknowns == 0) result = trues == known ? 1 : 0;
  }
  if (result < 0) return -1;
  if (fn == "nor" || fn == "nand") return result ? 0 : 1;
  return result;
}

static bool knownSmartJoin(const String &join) {
  return join == "interlock" || join == "toggle" || join == "rtrig" || join == "ftrig"
    || join == "ton" || join == "tof" || join == "tp" || join == "cycle" || join == "sched" || join == "astro" || join == "ramp"
    || join == "hyst" || join == "window" || join == "calib" || join == "smooth" || join == "lut"
    || join == "seq" || join == "ctu" || join == "timeout" || join == "failsafe" || join == "hoa" || join == "hours";
}

static int evalTimedGate(const GNode &gn, const int *bits, int n, const String &ruleId, int sod) {
  String join = gn.join;
  float sec = gn.value > 0 ? gn.value : 5.0f;
  float sec2 = gn.value2 > 0 ? gn.value2 : sec;
  uint32_t nowMs = millis();
  if (!nowMs) nowMs = 1;  // t0 == 0 znamená „neběží“ — přesně v okamžiku přetočení hodin by se časovač nespustil
  Latch *st = latchState(join + ":" + ruleId + ":" + gn.id);
  if (!st) return -1;
  int inp = n > 0 ? bits[0] : -1;
  st->runEnd = 0;
  st->runAt = nowMs;
  auto run = [&](uint32_t start, float s, bool on) {
    st->runTotal = (uint32_t)(s * 1000.0f);
    st->runEnd = start + st->runTotal;
    if (!st->runEnd) st->runEnd = 1;
    st->runOn = on;
  };

  if (join == "interlock") return gateLevel("interlock", bits, n);
  if (join == "toggle") {
    if (inp < 0) return -1;
    bool in = inp > 0;
    if (!st->hasPrev) { st->hasPrev = true; st->prev = in; }
    if (in && !st->prev) st->q = !st->q;
    st->prev = in;
    return st->q ? 1 : 0;
  }
  if (join == "rtrig") {
    if (inp < 0) return -1;
    bool in = inp > 0;
    bool rise = in && !st->prev;
    st->prev = in;
    st->hasPrev = true;
    return rise ? 1 : 0;
  }
  if (join == "ftrig") {
    if (inp < 0) return -1;
    bool in = inp > 0;
    bool fall = !in && st->prev;
    st->prev = in;
    st->hasPrev = true;
    return fall ? 1 : 0;
  }
  if (join == "ton") {
    if (inp < 0) return -1;
    if (!inp) { st->t0 = 0; st->q = false; return 0; }
    if (!st->t0) st->t0 = nowMs;
    st->q = ((uint32_t)(nowMs - st->t0) / 1000.0f) >= sec;
    if (!st->q) run(st->t0, sec, false);
    return st->q ? 1 : 0;
  }
  if (join == "tof") {
    if (inp < 0) return -1;
    if (inp) { st->q = true; st->t0 = 0; return 1; }
    if (st->q) {
      if (!st->t0) st->t0 = nowMs;
      if (((uint32_t)(nowMs - st->t0) / 1000.0f) >= sec) { st->q = false; st->t0 = 0; return 0; }
      run(st->t0, sec, true);
      return 1;
    }
    return 0;
  }
  if (join == "tp") {
    if (inp < 0) return -1;
    bool in = inp > 0;
    if (st->t0) {
      if (((uint32_t)(nowMs - st->t0) / 1000.0f) >= sec) { st->t0 = 0; st->q = false; }
      else st->q = true;
    } else if (in && !st->prev) {
      st->t0 = nowMs;
      st->q = true;
    }
    st->prev = in;
    st->hasPrev = true;
    if (st->t0 && st->q) run(st->t0, sec, true);
    return st->q ? 1 : 0;
  }
  if (join == "cycle") {
    if (inp == 0) { st->t0 = 0; st->phase = 0; return 0; }
    // bez platného vstupu (čidlo vypadlo) necyklovat dál naslepo
    if (inp < 0) { st->t0 = 0; st->phase = 0; return -1; }
    if (!st->t0) { st->t0 = nowMs; st->phase = 1; }
    float span = st->phase ? sec : sec2;
    if (((uint32_t)(nowMs - st->t0) / 1000.0f) >= span) {
      st->t0 = nowMs;
      st->phase = st->phase ? 0 : 1;
    }
    run(st->t0, st->phase ? sec : sec2, st->phase != 0);
    return st->phase ? 1 : 0;
  }
  if (join == "sched") {
    if ((int)gn.value == (int)gn.value2) return 1;  // „celý den“ platí i bez známého času (cyklovač)
    if (sod < 0) return -1;
    int start = (int)gn.value;
    int end = (int)gn.value2;
    if (start < 0) start = 0;
    if (end < 0) end = 0;
    if (start > 1439) start = 1439;
    if (end > 1439) end = 1439;
    int minute = (sod / 60) % 1440;
    if (start == end) return 1;
    if (start < end) return (minute >= start && minute < end) ? 1 : 0;
    return (minute >= start || minute < end) ? 1 : 0;
  }
  if (join == "astro") {
    if (sod < 0) return -1;
    int minute = (sod / 60) % 1440;
    int offset = (int)gn.value;
    int dawn = (6 * 60 + offset + 1440) % 1440;
    int dusk = (20 * 60 + offset + 1440) % 1440;
    bool day = dawn < dusk ? (minute >= dawn && minute < dusk) : (minute >= dawn || minute < dusk);
    return day ? 0 : 1;
  }
  if (join == "ramp" || join == "timeout") {
    if (inp < 0) return -1;
    if (!inp) { st->t0 = 0; return 0; }
    if (!st->t0) st->t0 = nowMs;
    bool done = ((uint32_t)(nowMs - st->t0) / 1000.0f) >= sec;
    if (!done) run(st->t0, sec, false);
    return done ? 1 : 0;
  }
  if (join == "ctu") {
    if (inp < 0) return -1;
    bool in = inp > 0;
    if (in && !st->prev) st->phase = (uint8_t)(st->phase + 1);
    st->prev = in;
    st->hasPrev = true;
    int target = (int)(gn.value > 0 ? gn.value : 5);
    if (target < 1) target = 1;
    if (target > 255) target = 255;  // počítadlo je 8bitové — dřív při cíli > 255 nikdy nedopočítalo
    if (st->phase >= target) { st->phase = 0; return 1; }
    return 0;
  }
  if (join == "hours") {
    if (inp == 1) {
      if (!st->last) st->last = nowMs;
      st->acc += (nowMs - st->last) / 1000.0f;
      st->last = nowMs;
    } else st->last = nowMs;
    float limitH = gn.value > 0 ? gn.value : 100.0f;
    return st->acc >= limitH * 3600.0f ? 1 : 0;
  }
  if (join == "window" || join == "hyst") {
    const Block *src = findBlock(gn.cardId);
    Live *lv = liveById(gn.cardId);
    if (!src || !lv) return -1;
    float reading = NAN;
    // vadné / odpojené čidlo = neznámá hodnota (dřív 0 °C → topení na hysterezi jelo pořád)
    if ((src->kind == Kind::Temperature || src->kind == Kind::Sensor || src->kind == Kind::AnalogChannel) && (lv->flags & HasTemp)) {
      if (!lv->valid) return -1;
      reading = lv->temp;
    }
    else if ((src->kind == Kind::PwmCurve || src->kind == Kind::PwmMap) && (lv->flags & HasOut)) reading = lv->out;
    else return -1;
    if (join == "window") {
      float lo = gn.value < gn.value2 ? gn.value : gn.value2;
      float hi = gn.value > gn.value2 ? gn.value : gn.value2;
      return (reading >= lo && reading <= hi) ? 1 : 0;
    }
    if (!st->q && reading <= gn.value) st->q = true;
    // horní mez: value2, když je nad dolní (i 0 °C při dolní −5 °C); jinak dolní + 1
    if (st->q && reading >= (gn.value2 > gn.value ? gn.value2 : gn.value + 1)) st->q = false;
    return st->q ? 1 : 0;
  }
  return gateLevel(n > 0 ? "and" : "and", bits, n);
}

static void applyRules() {
  int idx[32];
  int n = 0;
  for (int i = 0; i < (int)gCfg.blocks.size() && n < 32; i++) {
    if (gCfg.blocks[i].kind == Kind::Rule) idx[n++] = i;
  }
  for (int a = 0; a < n; a++) {
    for (int b = a + 1; b < n; b++) {
      if (gCfg.blocks[idx[b]].order < gCfg.blocks[idx[a]].order) {
        int swap = idx[a];
        idx[a] = idx[b];
        idx[b] = swap;
      }
    }
  }
  for (int i = 0; i < n; i++) {
    const Block &rule = gCfg.blocks[idx[i]];
    Live *lv = liveById(rule.id);
    String fn = rule.join;
    if (fn != "or" && fn != "xor" && fn != "nand" && fn != "nor" && fn != "not" && fn != "rs") fn = "and";
    int bits[8];
    int nbits = collectConds(rule.when, bits);
    int result = -1;
    if (!rule.gNodes.empty()) {
      const int MAXN = 24;
      int yesv[MAXN];
      int nov[MAXN];
      int outv[MAXN];
      int kind[MAXN];
      for (int k = 0; k < MAXN; k++) { yesv[k] = nov[k] = outv[k] = -2; kind[k] = 0; }
      int ncount = (int)rule.gNodes.size();
      if (ncount > MAXN) ncount = MAXN;
      auto findNi = [&](const String &id) -> int {
        for (int k = 0; k < ncount; k++) if (rule.gNodes[k].id == id) return k;
        return -1;
      };
      for (int k = 0; k < ncount; k++) {
        const GNode &gn = rule.gNodes[k];
        if (gn.kind == "cond") {
          kind[k] = 1;
          Cond c;
          c.id = gn.cardId;
          c.op = gn.op;
          c.value = gn.value;
          c.neg = gn.neg;
          outv[k] = conditionHit(c);
        } else if (gn.kind == "gate") kind[k] = 2;
        else if (gn.kind == "act") kind[k] = 3;
      }
      auto edgeSig = [&](const GEdge &e) -> int {
        int fi = findNi(e.from);
        if (fi < 0) return -1;
        if (e.fromPort == "yes") return yesv[fi] == -2 ? -1 : yesv[fi];
        if (e.fromPort == "no") return nov[fi] == -2 ? -1 : nov[fi];
        return outv[fi] == -2 ? -1 : outv[fi];
      };
      auto sourceReady = [&](const GEdge &e) -> bool {
        int fi = findNi(e.from);
        if (fi < 0) return false;
        if (kind[fi] == 1) return true;
        if (kind[fi] == 2) return yesv[fi] != -2;
        return false;
      };
      int guard = ncount + 3;
      while (guard-- > 0) {
        bool progressed = false;
        for (int k = 0; k < ncount; k++) {
          if (kind[k] != 2 || yesv[k] != -2) continue;
          const GNode &gn = rule.gNodes[k];
          String join = gn.join;
          if (join != "or" && join != "xor" && join != "nand" && join != "nor" && join != "not" && join != "rs" && !knownSmartJoin(join)) join = "and";
          if (join == "rs") {
            int setBits[8]; int nset = 0;
            int resetBits[8]; int nreset = 0;
            bool ready = true;
            for (auto &e : rule.gEdges) {
              if (e.to != gn.id) continue;
              if (!sourceReady(e)) { ready = false; break; }
              int sig = edgeSig(e);
              if (e.toPort == "reset") { if (nreset < 8) resetBits[nreset++] = sig; }
              else { if (nset < 8) setBits[nset++] = sig; }
            }
            if (!ready) continue;
            int set = gateLevel("and", setBits, nset);
            int reset = gateLevel("and", resetBits, nreset);
            bool *q = latchOf(rule.id + ":" + gn.id);
            int stepResult = 0;
            if (q) {
              if (reset == 1) *q = false;
              else if (set == 1) *q = true;
              stepResult = *q ? 1 : 0;
            }
            yesv[k] = stepResult;
            nov[k] = stepResult ? 0 : 1;
            outv[k] = stepResult;
            progressed = true;
            continue;
          }
          int inBits[8]; int nin = 0;
          bool ready = true;
          bool needsIn = join != "sched" && join != "astro" && join != "window" && join != "hyst";
          for (auto &e : rule.gEdges) {
            if (e.to != gn.id) continue;
            if (e.toPort == "set" || e.toPort == "reset") continue;
            if (needsIn && !sourceReady(e)) { ready = false; break; }
            if (nin < 8) inBits[nin++] = edgeSig(e);
          }
          if (!ready) continue;
          int sod = engineSecondOfDay();
          int hit = knownSmartJoin(join) ? evalTimedGate(gn, inBits, nin, rule.id, sod) : gateLevel(join, inBits, nin);
          yesv[k] = hit;
          nov[k] = hit < 0 ? -1 : (hit ? 0 : 1);
          outv[k] = hit;
          progressed = true;
        }
        if (!progressed) break;
      }
      for (int k = 0; k < ncount; k++) {
        if (kind[k] != 3) continue;
        const GNode &gn = rule.gNodes[k];
        bool fire = false;
        for (auto &e : rule.gEdges) {
          if (e.to != gn.id) continue;
          int sig = edgeSig(e);
          if (sig == 1) fire = true;
        }
        if (fire) {
          Act a;
          a.id = gn.cardId;
          a.act = gn.act;
          a.value = gn.value;
          a.doseMl = gn.value;
          a.rgbR = gn.rgbR;
          a.rgbG = gn.rgbG;
          a.rgbB = gn.rgbB;
          a.rgbAddr = gn.rgbAddr;
          a.rgbEffect = gn.rgbEffect;
          a.rgbBlinkMs = gn.rgbBlinkMs;
          a.rgbAll = gn.rgbAll;
          applyAction(a);
        }
      }
      int root = -1;
      for (int k = 0; k < ncount; k++) {
        if (kind[k] != 2) continue;
        bool hasGateIn = false;
        for (auto &e : rule.gEdges) {
          if (e.to != rule.gNodes[k].id) continue;
          int fi = findNi(e.from);
          if (fi >= 0 && kind[fi] == 2) hasGateIn = true;
        }
        if (!hasGateIn) { root = k; break; }
        if (root < 0) root = k;
      }
      if (root >= 0) result = yesv[root];
    } else if (rule.steps.empty() && fn == "rs") {
      int resetBits[8];
      int nreset = collectConds(rule.reset, resetBits);
      int set = gateLevel("and", bits, nbits);
      int reset = gateLevel("and", resetBits, nreset);
      bool *q = latchOf(rule.id);
      if (q) {
        if (reset == 1) *q = false;
        else if (set == 1) *q = true;
        result = *q ? 1 : 0;
      }
      if (result >= 0) {
        const std::vector<Act> &acts = result == 1 ? rule.thenDo : rule.elseDo;
        for (auto &act : acts) applyAction(act);
      }
    } else if (rule.steps.empty()) {
      result = gateLevel(fn, bits, nbits);
      if (result >= 0) {
        const std::vector<Act> &acts = result == 1 ? rule.thenDo : rule.elseDo;
        for (auto &act : acts) applyAction(act);
      }
    } else {
      for (int s = 0; s < (int)rule.steps.size(); s++) {
        const Step &step = rule.steps[s];
        String stepFn = step.join;
        if (stepFn != "or" && stepFn != "xor" && stepFn != "nand" && stepFn != "nor" && stepFn != "not" && stepFn != "rs") stepFn = fn;
        if (stepFn == "rs") {
          int setBits[8];
          int resetBits[8];
          int set = gateLevel("and", setBits, collectConds(step.when, setBits));
          int reset = gateLevel("and", resetBits, collectConds(step.reset, resetBits));
          bool *q = latchOf(s == 0 ? rule.id : rule.id + ":" + String(s));
          int stepResult = -1;
          if (q) {
            if (reset == 1) *q = false;
            else if (set == 1) *q = true;
            stepResult = *q ? 1 : 0;
          }
          if (result < 0) result = stepResult;
          if (stepResult < 0) continue;
          const std::vector<Act> &acts = stepResult == 1 ? step.thenDo : step.elseDo;
          for (auto &act : acts) applyAction(act);
          continue;
        }
        // páry „podmínka → akce“: starý zápis (krok bez vlastní spojky) nebo „a zároveň“. Krok s vlastní
        // spojkou NEBO/XOR… se vyhodnotí jako hradlo — dřív se spojka ignorovala a ztratila.
        bool paired = (!step.join.length() || step.join == "and") && step.when.size() > 1 && step.when.size() == step.thenDo.size() && step.elseDo.empty();
        if (paired) {
          int known = 0;
          int trues = 0;
          int rows = (int)step.when.size();
          if (rows > 8) rows = 8;
          for (int r = 0; r < rows; r++) {
            if (!step.when[r].id.length()) continue;
            int hit = conditionHit(step.when[r]);
            if (hit < 0) continue;
            known++;
            if (hit == 1) {
              trues++;
              if (r < (int)step.thenDo.size()) applyAction(step.thenDo[r]);
            } else if (r < (int)step.elseDo.size()) {
              applyAction(step.elseDo[r]);
            }
          }
          if (result < 0) result = known == 0 ? -1 : (trues > 0 ? 1 : 0);
          continue;
        }
        int stepBits[8];
        int stepCount = collectConds(step.when, stepBits);
        int stepResult = gateLevel(stepFn, stepBits, stepCount);
        if (result < 0) result = stepResult;
        if (stepResult < 0) continue;
        const std::vector<Act> &acts = stepResult == 1 ? step.thenDo : step.elseDo;
        for (auto &act : acts) applyAction(act);
      }
    }
    if (lv) {
      lv->valid = result >= 0;
      lv->output = result == 1;
      lv->flags = (uint8_t)(lv->flags | HasOutput);
    }
  }
}

static void pollBuses(uint32_t now) {
  for (int i = 0; i < busCount; i++) {
    Bus &bus = buses[i];
    if (!bus.waiting) {
      if (now - bus.requestedAt >= 2000) {
        bus.sensor->requestTemperatures();
        bus.waiting = true;
        bus.requestedAt = now;
      }
    } else if (now - bus.requestedAt >= 800) {
      float t = bus.sensor->getTempCByIndex(0);
      if (t > -100.0f && t < 125.0f) {
        bus.temp = t;
        bus.valid = true;
        bus.fails = 0;
      } else {
        bus.fails++;
        bus.valid = false;
      }
      bus.waiting = false;
    }
  }
}

void engineBegin() {
  for (int i = 0; i < 64; i++) {
    lastDuty[i] = -1;
    lastLevel[i] = -1;
    levelKnown[i] = false;
    pwmFadeActive[i] = false;
  }
  doserBegin();
  // Bezpečný start: karty s „po zapnutí desky vypnuto“ zapomenou ruční zapnutí —
  // čerpadlo ani topení po výpadku proudu samo nenaskočí (automatizace ho zapne, jen když má).
  bool changed = false;
  for (auto &b : gCfg.blocks) {
    if (!b.bootOff) continue;
    if ((b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule) && (b.on || b.manual)) {
      b.on = false;
      b.manual = false;
      changed = true;
    } else if ((b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap) && b.manual) {
      b.manual = false;
      changed = true;
    } else if (b.kind == Kind::Motor && b.manualValue != 0) {  // DC motor se po výpadku sám nerozjede
      b.manualValue = 0;
      changed = true;
    }
  }
  if (changed) {
    journalPush("boot", L("Po startu vypnuto, co bylo zapnuté ručně (bezpečný start).", "After start, manually switched-on outputs are off (safe start)."));
    requestSave();
  }
  clockSource = ClockSource::None;
  clockBaseSod = 0;
  clockBaseMs = millis();
  engineNoteConfig();
}

static void autoOffTick(uint32_t now) {
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::DigitalOut || b.pulseMs > 0 || b.autoOffSec <= 0) continue;
    Live *lv = liveById(b.id);
    if (!lv) continue;
    AutoOffMem *m = autoOffOf(b.id, true);
    if (!m) continue;
    bool req = lv->output;
    if (req && !m->prev) {
      m->at = now;
      m->expired = false;
    }
    if (!req) m->expired = false;
    if (req && !m->expired && now - m->at >= (uint32_t)b.autoOffSec * 1000UL) {
      m->expired = true;
      m->offs++;
      if (b.on) {
        b.on = false;  // ruční zapnutí se vrátí do „vypnuto“ a uloží se
        requestSave();
      }
    }
    m->prev = req;
    if (m->expired) {
      lv->output = false;
      writeDigOut(b, false);
    }
  }
}

// Po automatizacích: co hlídá krmení nebo denní limit, ukaž vypnuté; počítej minuty chodu.
static void guardTick(uint32_t now) {
  int sod = engineSecondOfDay();
  bool newDay = false;
  if (sod >= 0) {
    if (daySod >= 0 && sod + 3600 < daySod) newDay = true;  // přes půlnoc
    daySod = sod;
  } else if (now - dayStartMs >= 86400000UL) {
    newDay = true;  // bez hodin: po 24 h chodu desky
  }
  if (newDay) {
    dayStartMs = now;
    for (auto &m : dayMems) { m.onMs = 0; m.told = false; }
  }
  uint32_t dt = dayLastMs ? now - dayLastMs : 0;
  if (dt > 5000) dt = 5000;
  dayLastMs = now;
  bool feeding = feedActive();
  if (feedUntil && !feeding) {
    feedUntil = 0;
    journalPush("out", L("Krmení skončilo, vše jede dál.", "Feeding is over, everything runs again."));
  }
  for (auto &b : gCfg.blocks) {
    bool dig = b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule;
    bool pwm = b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap;
    if (!dig && !pwm) continue;
    Live *lv = liveById(b.id);
    if (!lv) continue;
    if (guardOff(b)) {
      if (dig) lv->output = false;
      else lv->out = 0;
    }
    if (b.kind != Kind::DigitalOut || b.dayMaxMin <= 0 || b.pulseMs > 0) continue;
    DayMem *m = dayOf(b.id, true);
    if (!m) continue;
    if (lv->output) m->onMs += dt;
    if (!m->told && dayHit(b)) {
      m->told = true;
      writeDigOut(b, false);
      if (b.on) {
        b.on = false;  // ruční zapnutí se vrátí do „vypnuto“
        requestSave();
      }
      String msg = b.name + L(": denní limit ", ": daily limit ") + b.dayMaxMin +
                   L(" min chodu vyčerpán — do půlnoci zůstane vypnuté.", " min of running used up — stays off until midnight.");
      journalPush("alarm", msg.c_str());
    }
  }
}

void engineTick() {
  uint32_t now = millis();
  pollBuses(now);
  float water = 25;
  bool waterKnown = false;
  for (int i = 0; i < busCount; i++) {
    if (!buses[i].valid) continue;
    water = buses[i].temp;
    waterKnown = true;
    break;
  }
  sensorsSetWater(water, waterKnown);
  sensorsPoll(now);
  motionFast(now);
  uint32_t tickMs = boardRgbNeedsFastTick() ? 40 : 100;
  if (!kick && now - lastTick < tickMs) return;
  kick = false;
  lastTick = now;

  memset(pend, 0, sizeof(pend));
  memset(ruleWrote, 0, sizeof(ruleWrote));
  deferOut = true;
  deferExpander = true;  // výstupy na PCF: zapsat jednou na konci kroku, jen když se změnily
  float simSeconds = now / 1000.0f;
  int sod = engineSecondOfDay();
  bool timeOk = sod >= 0;
  float minute = timeOk ? sod / 60.0f : 0;
  int minuteInt = timeOk ? sod / 60 : 0;

  int n = 0;
  for (auto &b : gCfg.blocks) {
    if (n >= 32) break;
    Live &lv = lives[n++];
    lv.id = b.id;
    lv.out = 0;
    lv.temp = 0;
    lv.output = false;
    lv.valid = false;
    lv.manual = false;
    lv.flags = 0;
    lv.extra = 0;
    lv.hasExtra = false;

    if (b.kind == Kind::Temperature) {
      float temp = 0;
      bool valid = false;
      tempOf(b, simSeconds, temp, valid);
      lv.temp = temp;
      lv.valid = valid;
      lv.flags = HasTemp;
    } else if (b.kind == Kind::Sensor) {
      float temp = 0;
      float extra = 0;
      bool valid = false;
      bool hasExtra = false;
      sensorsRead(b, temp, valid, extra, hasExtra);
      lv.temp = temp;
      lv.extra = extra;
      lv.valid = valid;
      lv.hasExtra = hasExtra;
      lv.flags = HasTemp;
    } else if (b.kind == Kind::PwmCurve) {
      bool sim = pwmSimIncludes(b.id);
      float useMinute = sim ? (float)enginePwmSimMinute() : minute;
      bool haveTime = sim || timeOk;
      lv.manual = b.manual && !sim;
      int dShift = sim ? 0 : daylightShiftMin(pwmGroupParent(b.id));
      lv.out = clampRange(lv.manual ? b.manualValue : (haveTime ? curveAtShifted(b.points, useMinute, dShift) : 0), 0, 100);
      applyPwmGroupMode(b, lv, sim);
      if (b.feedPause && feedActive()) lv.out = 0;
      lv.flags = HasOut | HasManual;
      writePwm(b.pin, lv.out, b.invert, b.fadeMs, b.fadeStep, b.fadeStepMs);
      pwmFadeTick(b);
    } else if (b.kind == Kind::PwmMap) {
      lv.manual = b.manual;
      lv.flags = HasOut | HasManual | HasTemp;
      if (b.manual) {
        lv.out = clampRange(b.manualValue, 0, 100);
        lv.valid = true;
      } else {
        const Block *src = findBlock(b.input);
        float temp = 0;
        bool valid = false;
        if (src) valueOf(*src, simSeconds, temp, valid);
        lv.temp = temp;
        lv.valid = valid;
        lv.out = valid ? clampRange(mapRange(temp, b.inMin, b.inMax, b.outMin, b.outMax), 0, 100) : 0;
      }
      applyPwmGroupMode(b, lv, false);
      if (b.feedPause && feedActive()) lv.out = 0;
      lv.flags = HasOut | HasManual | HasTemp;
      writePwm(b.pin, lv.out, b.invert, b.fadeMs, b.fadeStep, b.fadeStepMs);
      pwmFadeTick(b);
    } else if (b.kind == Kind::PwmGroup) {
      lv.out = 0;
      lv.valid = false;
      lv.flags = HasOut;
    } else if (b.kind == Kind::BoardRgb || b.kind == Kind::PixelStrip) {
      uint8_t inR = (uint8_t)clampRange((float)b.rgbR, 0, 255);
      uint8_t inG = (uint8_t)clampRange((float)b.rgbG, 0, 255);
      uint8_t inB = (uint8_t)clampRange((float)b.rgbB, 0, 255);
      uint8_t outR, outG, outB;
      boardRgbEffectOut(b, inR, inG, inB, now, outR, outG, outB);
      lv.rgbR = outR;
      lv.rgbG = outG;
      lv.rgbB = outB;
      lv.manual = true;
      lv.flags = HasRgb | HasManual;
      const String &fx = b.rgbEffect.length() ? b.rgbEffect : "solid";
      bool cacheOk = !boardRgbEffectAnimated(fx);
      if (b.id == gStripOwner) {
        if (b.kind == Kind::PixelStrip && b.pin >= 0) {
          uint16_t order = b.metric == "rgb" ? (NEO_RGB + NEO_KHZ800) : (NEO_GRB + NEO_KHZ800);
          ensureStrip(b.pin, b.pixelCount < 1 ? 1 : b.pixelCount, order);  // počet/pořadí změněné bez přenastavení
        }
        writeBoardRgbStrip(b, lv.rgbR, lv.rgbG, lv.rgbB, b.rgbBrightness, cacheOk);
      }
    } else if (b.kind == Kind::BinarySensor) {
      bool on = false;
      if (sensorsBinaryRead(b, on)) {
        lv.output = on;
        lv.valid = true;
      }
      lv.flags = HasOutput;
    } else if (b.kind == Kind::AnalogChannel) {
      float v = 0;
      bool ok = false;
      sensorsAnalogRead(b, v, ok);
      lv.temp = v;
      lv.valid = ok;
      lv.flags = HasTemp;
    } else if (b.kind == Kind::Schedule) {
      bool autoOn = timeOk && scheduleOn(b.windows, minuteInt, b.weekdays);
      lv.output = autoOn;
      lv.flags = HasOutput;
    } else if (b.kind == Kind::Ads1115 || b.kind == Kind::AnalogMux || b.kind == Kind::I2cBus || b.kind == Kind::OneWireBus || b.kind == Kind::SpiBus) {
      lv.valid = true;
    } else if (b.kind == Kind::DigitalOut) {
      lv.output = b.pulseMs > 0 ? motionPulseActive(b.id) : b.on;
      lv.flags = HasOutput;
      writeDigOut(b, lv.output);
    } else if (b.kind == Kind::DigitalSchedule) {
      bool autoOn = timeOk && scheduleOn(b.windows, minuteInt, 127);
      lv.manual = b.manual;
      lv.output = b.manual ? b.on : autoOn;
      lv.flags = HasOutput | HasManual;
      writeDigOut(b, lv.output);
    } else if (b.kind == Kind::Rule) {
      lv.output = false;
      lv.valid = false;
      lv.flags = HasOutput;
    } else if (b.kind == Kind::Notify) {
      lv.output = false;  // zapne ji jen automatizace; náběžná hrana = odeslat
      lv.valid = true;
      lv.flags = HasOutput;
    } else if (b.kind == Kind::Thermostat) {
      const Block *src = findBlock(b.input);
      float temp = 0;
      bool valid = false;
      if (src && (src->kind == Kind::Temperature || src->kind == Kind::Sensor)) valueOf(*src, simSeconds, temp, valid);
      int ti = thermoIndex(b.id);
      if (!valid) {
        thermos[ti].fails++;
        if (thermos[ti].fails >= 3 || !thermos[ti].have) thermos[ti].on = false;
      } else {
        thermos[ti].fails = 0;
        thermos[ti].have = true;
        thermos[ti].on = thermostatNext(thermos[ti].on, temp, b.target, b.hysteresis, b.mode, b.tmin, b.tmax);
      }
      lv.temp = temp;
      lv.valid = valid;
      lv.output = thermos[ti].on && !guardOff(b);  // při krmení / blokaci relé stojí — stav má odpovídat
      lv.flags = HasTemp | HasOutput;
      writeDigOut(b, thermos[ti].on);
    } else if (b.kind == Kind::Doser) {
      lv.output = false;
      lv.flags = HasOutput;
    } else if (b.kind == Kind::I2cExpander) {
      lv.valid = true;
    } else if (b.kind == Kind::Buzzer) {
      lv.output = buzzActive(b.id);
      lv.flags = HasOutput;
    } else if (isMotionKind(b.kind)) {
      lv.out = motionPos(b.id);
      lv.output = motionMoving(b.id);
      lv.valid = true;
      lv.flags = HasOut | HasOutput;
    }
  }
  liveCount = n;
  for (int i = 0; i < liveCount; i++) {
    const Block *block = findBlock(lives[i].id);
    if (!block || block->kind != Kind::PwmGroup) continue;
    float sum = 0;
    int count = 0;
    for (auto &mid : block->members) {
      Live *src = liveById(mid);
      if (!src || !(src->flags & HasOut)) continue;
      sum += src->out;
      count++;
    }
    lives[i].out = count ? clampRange(sum / count, 0, 100) : 0;
    lives[i].valid = count > 0;
  }
  deferOut = false;
  applyRules();
  for (int pin = 0; pin < 64; pin++) {
    if (ruleWrote[pin]) continue;
    PendOut &q = pend[pin];
    if (q.pwm) writePwm(pin, q.pct, q.invert, q.fadeMs, q.fadeStep, q.fadeStepMs);
    else if (q.dig) writeDig(pin, q.on, q.activeLow);
  }
  autoOffTick(now);
  guardTick(now);
  motionTick(now);
  buzzTick(now);
  deferExpander = false;
  expanderCommit();
  // v3: zprávy na mobil — po vyhodnocení automatizací
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Notify) continue;
    Live *lv = liveById(b.id);
    if (!lv) continue;
    String valueText;
    if (b.input.length()) {
      const Block *src = findBlock(b.input);
      Live *sl = liveById(b.input);
      if (src && sl) {
        if ((sl->flags & HasTemp) && sl->valid) {
          valueText = String(sl->temp, 1);
          if (src->kind == Kind::Sensor || src->kind == Kind::Temperature) {
            String u = src->kind == Kind::Temperature ? String("C") : String(sensorUnit(*src));
            if (u == "C") u = "°C";
            valueText += " " + u;
          }
        } else if (sl->flags & HasOutput) valueText = sl->output ? L("zapnuto", "on") : L("vypnuto", "off");
      }
    }
    int sodNow = engineSecondOfDay();
    char tbuf[8];
    if (sodNow >= 0) snprintf(tbuf, sizeof(tbuf), "%02d:%02d", sodNow / 3600, (sodNow / 60) % 60);
    else snprintf(tbuf, sizeof(tbuf), "--:--");
    notifyEdge(b, lv->output, valueText, String(tbuf));
  }
  doserTick(now);
  historyTick(now);
  eventsTick(now);
  for (auto &b : gCfg.blocks) {
    if (b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap) pwmFadeTick(b);
  }

  if (pwmSim.active && millis() - pwmSim.startedMs >= pwmSim.durationMs) {
    engineStopPwmSim();
  }

  static uint32_t lastOled = 0;
  // displej na sběrnici I2C počká, než BH1750 doměří (sběrnice má být při měření tichá)
  if (now - lastOled >= 1000 && !sensorsI2cQuiet()) {
    lastOled = now;
    String lines[8];
    int count = 0;
    const Block *oled = nullptr;
    for (auto &b : gCfg.blocks) {
      if (b.kind == Kind::Display) {
        oled = &b;
        break;
      }
    }

    auto pushOled = [&](const Block &block) {
      if (count >= 8) return;
      Live *lv = liveById(block.id);
      String row = block.name;
      row += " ";
      if (block.kind == Kind::Temperature || block.kind == Kind::Sensor) {
        if (lv && lv->valid) {
          row += String(lv->temp, 1);
          row += sensorUnit(block);
        } else row += "--";
        lines[count++] = row;
        if (lv && lv->hasExtra && block.source == "ph" && count < 8) {  // druhý řádek jen odhad CO₂ z pH
          String co2 = "CO2 ";
          co2 += String(lv->extra, 1);
          lines[count++] = co2;
        }
        return;
      }
      if (block.kind == Kind::BoardRgb) {
        if (!lv) return;
        row += String(lv->rgbR);
        row += ",";
        row += String(lv->rgbG);
        row += ",";
        row += String(lv->rgbB);
        lines[count++] = row;
        return;
      }
      if (block.kind == Kind::PwmCurve || block.kind == Kind::PwmMap || block.kind == Kind::PwmGroup) {
        row += String(lv ? lv->out : 0, 0);
        row += "%";
        lines[count++] = row;
        return;
      }
      if (block.kind == Kind::Rule) {
        RunTimer t;
        row += blockTimer(block, t) ? timerText(t.leftMs) : String(lv && lv->valid && lv->output ? "ON" : "OFF");
        lines[count++] = row;
        return;
      }
      if (block.kind == Kind::DigitalOut || block.kind == Kind::DigitalSchedule || block.kind == Kind::Thermostat) {
        row += (lv && lv->output) ? "ON" : "OFF";
        RunTimer t;
        if (blockTimer(block, t)) {
          row += " ";
          row += timerText(t.leftMs);
        }
        if (block.kind == Kind::Thermostat && lv && lv->valid) {
          row += " ";
          row += String(lv->temp, 1);
          row += "C";
        }
        lines[count++] = row;
        return;
      }
      lines[count++] = row;
    };

    if (oled && !oled->members.empty()) {
      for (auto &mid : oled->members) {
        if (count >= 8) break;
        const Block *src = findBlock(mid);
        if (src) pushOled(*src);
      }
    } else {
      lines[count++] = "Plugo";
      for (int i = 0; i < liveCount && count < 8; i++) {
        const Block *block = findBlock(lives[i].id);
        if (!block || !block->pinned) continue;
        if (block->kind != Kind::Temperature && block->kind != Kind::Sensor) continue;
        pushOled(*block);
      }
      if (count == 1 && oled) lines[count++] = L("Vyberte radky", "Pick rows");
    }
    if (!count) {
      lines[count++] = "Plugo";
      lines[count++] = L("Bez OLED", "No OLED");
    }
    bool designed = false;
    if (oled && oled->source == "ssd1306" && oled->layoutJson.indexOf("\"items\"") >= 0) {
      // v3.3 návrhář displeje: {items:[{type,id,text,x,y,size,sec,unit,year}]} — x/y v pixelech.
      JsonDocument doc;
      if (!deserializeJson(doc, oled->layoutJson)) {
        JsonArray items = doc["items"].as<JsonArray>();
        if (!items.isNull()) {
          designed = true;
          sensorsOledClear();
          int sod = engineSecondOfDay();
          for (JsonObject w : items) {
            const char *type = w["type"] | "text";
            String t;
            if (!strcmp(type, "time")) {
              if (sod < 0) t = (w["sec"] | false) ? "--:--:--" : "--:--";
              else {
                char buf[12];
                if (w["sec"] | false) snprintf(buf, sizeof buf, "%02d:%02d:%02d", sod / 3600, (sod / 60) % 60, sod % 60);
                else snprintf(buf, sizeof buf, "%02d:%02d", sod / 3600, (sod / 60) % 60);
                t = buf;
              }
            } else if (!strcmp(type, "date")) {
              bool year = w["year"] | false;
              if (ntpReady()) {
                time_t nowT = time(nullptr);
                struct tm ti;
                localtime_r(&nowT, &ti);
                char buf[16];
                if (year) snprintf(buf, sizeof buf, "%d.%d.%d", ti.tm_mday, ti.tm_mon + 1, ti.tm_year + 1900);
                else snprintf(buf, sizeof buf, "%d.%d.", ti.tm_mday, ti.tm_mon + 1);
                t = buf;
              } else t = year ? "--.--.----" : "--.--.";
            } else if (!strcmp(type, "value") || !strcmp(type, "name")) {
              const char *bid = w["id"] | "";
              const Block *src = findBlock(bid);
              Live *lv = liveById(bid);
              if (!src) t = "?";
              else if (!strcmp(type, "name")) t = src->name;
              else if (!lv) t = "--";
              else if (src->kind == Kind::Temperature || src->kind == Kind::Sensor || src->kind == Kind::AnalogChannel) {
                int dec = w["dec"] | 1;  // záporné číslo dřív přeteklo v String() → pád a restarty dokola
                if (dec < 0) dec = 0;
                if (dec > 3) dec = 3;
                t = lv->valid ? String(lv->temp, (unsigned)dec) : String("--");
                if (lv->valid && (w["unit"] | true)) t += sensorUnit(*src);
              } else if (src->kind == Kind::PwmCurve || src->kind == Kind::PwmMap || src->kind == Kind::PwmGroup) {
                t = String(lv->out, 0) + "%";
              } else if (src->kind == Kind::Thermostat) {
                t = lv->valid ? String(lv->temp, 1) + "C" : String("--");
              } else if (src->kind == Kind::Rule) {
                RunTimer rt;
                t = blockTimer(*src, rt) ? timerText(rt.leftMs) : String(lv->valid && lv->output ? "ON" : "OFF");
              } else {
                t = lv->output ? "ON" : "OFF";
                RunTimer rt;
                if (blockTimer(*src, rt)) t += " " + timerText(rt.leftMs);
              }
            } else {
              t = w["text"] | "";
            }
            sensorsOledText(w["x"] | 0, w["y"] | 0, w["size"] | 1, t);
          }
          sensorsOledFlush(*oled);
        }
      }
    }
    if (oled && !designed) {
      if (oled->layoutJson.length() && oled->source == "ssd1306") {
        JsonDocument doc;
        if (!deserializeJson(doc, oled->layoutJson)) {
          JsonArray widgets = doc["widgets"].as<JsonArray>();
          if (widgets.isNull() && doc.is<JsonArray>()) widgets = doc.as<JsonArray>();
          if (!widgets.isNull() && widgets.size() > 0) {
            String wtext[16];
            int xs[16], ys[16], ws[16], pages[16];
            int wn = 0;
            for (JsonObject w : widgets) {
              if (wn >= 16) break;
              const char *type = w["type"] | "text";
              const char *bid = w["blockId"] | w["id"] | "";
              String t = w["text"] | "";
              if (!strcmp(type, "value") && bid[0]) {
                const Block *src = findBlock(bid);
                Live *lv = liveById(bid);
                if (src && lv) {
                  if (src->kind == Kind::Temperature || src->kind == Kind::Sensor || src->kind == Kind::AnalogChannel) {
                    t = lv->valid ? String(lv->temp, 1) : String("--");
                  } else if (src->kind == Kind::PwmCurve || src->kind == Kind::PwmMap) {
                    t = String(lv->out, 0) + "%";
                  } else if (src->kind == Kind::DigitalOut || src->kind == Kind::DigitalSchedule || src->kind == Kind::Thermostat || src->kind == Kind::BinarySensor || src->kind == Kind::Schedule) {
                    t = lv->output ? "ON" : "OFF";
                  }
                }
              }
              wtext[wn] = t;
              xs[wn] = w["x"] | 0;
              ys[wn] = w["y"] | wn;
              ws[wn] = w["w"] | 21;
              pages[wn] = ys[wn];
              wn++;
            }
            sensorsPaintLayout(*oled, wtext, xs, ys, ws, pages, wn);
          } else sensorsPaint(*oled, lines, count);
        } else sensorsPaint(*oled, lines, count);
      } else sensorsPaint(*oled, lines, count);
    }
  }

  static uint32_t lastWs = 0;
  if (now - lastWs >= 800) {
    lastWs = now;
    JsonDocument doc;
    doc["secondOfDay"] = engineSecondOfDay();
    doc["timeSource"] = engineTimeSource();
    doc["uptime"] = millis() / 1000;
    doc["version"] = ESP_OS_VERSION;
    doc["board"] = boardId();
    engineWriteState(doc["blocks"].to<JsonObject>());
    String out;
    serializeJson(doc, out);
    wsBroadcastState(out);
  }
  journalLoop();
}

/* ---------- v3 bod 7: historie měření (jen v RAM, po restartu začíná znovu) ----------
 * Krátká řada: 90 vzorků po 10 s (15 minut). Dlouhá: 288 průměrů po 5 min (24 h).
 * Až 16 řad (čidla i výstupy); volné místo po smazané kartě se znovu použije.
 * Výstupy (spínače, termostat, stmívání) se zapisují v % (0 = vyp, 100 = zap) — z nich se kreslí pás „Dnešek“. */
#define HIST_SLOTS 16
#define HIST_SHORT 90
#define HIST_LONG 288
/* Body grafu v 16 bitech (IEEE half: 3 platné číslice, do ±65 000) — dřív float, 24 kB v jednom bloku
   ubíralo paměť, kterou potřebuje HTTPS u zpráv. Pro graf přesnost stačí. */
static uint16_t f2h(float f) {
  if (isnan(f)) return 0x7E00;
  uint32_t x;
  memcpy(&x, &f, 4);
  uint16_t sign = (x >> 16) & 0x8000;
  int32_t e = (int32_t)((x >> 23) & 0xFF) - 127 + 15;
  uint32_t m = x & 0x7FFFFF;
  if (e >= 31) return sign | 0x7BFF;            // moc velké → největší číslo
  if (e <= 0) {                                 // malé → subnormální / nula
    if (e < -10) return sign;
    m |= 0x800000;
    return sign | (uint16_t)((m >> (14 - e)) + ((m >> (13 - e)) & 1));
  }
  uint16_t h = sign | (uint16_t)(e << 10) | (uint16_t)(m >> 13);
  if (m & 0x1000) h++;                          // zaokrouhlení
  return h;
}
static float h2f(uint16_t h) {
  uint32_t sign = (uint32_t)(h & 0x8000) << 16;
  int e = (h >> 10) & 0x1F;
  uint32_t m = h & 0x3FF;
  uint32_t x;
  if (e == 31) return m ? NAN : (sign ? -65504.0f : 65504.0f);
  if (e == 0) {
    float v = ldexpf((float)m, -24);
    return sign ? -v : v;
  }
  x = sign | ((uint32_t)(e - 15 + 127) << 23) | (m << 13);
  float f;
  memcpy(&f, &x, 4);
  return f;
}
struct HistSeries {
  String id;
  uint16_t s[HIST_SHORT];
  uint16_t l[HIST_LONG];
  uint16_t sHead, sCount, lHead, lCount;
  float acc;
  uint16_t accN;
};
static HistSeries *hist = nullptr;
static uint32_t histShortMs = 0;
static uint32_t histLongMs = 0;

static bool histIsOutput(const Block &b) {
  return b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule || b.kind == Kind::Thermostat ||
         b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap || isMotionKind(b.kind);
}
static bool histWanted(const Block &b) {
  return b.kind == Kind::Sensor || b.kind == Kind::Temperature || b.kind == Kind::AnalogChannel || histIsOutput(b);
}
static HistSeries *histSlot(const String &id, bool create) {
  if (!hist) {
    if (!create) return nullptr;
    hist = new (std::nothrow) HistSeries[HIST_SLOTS];
    if (!hist) return nullptr;
    for (int i = 0; i < HIST_SLOTS; i++) { hist[i].id = ""; hist[i].sHead = hist[i].sCount = hist[i].lHead = hist[i].lCount = 0; hist[i].acc = 0; hist[i].accN = 0; }
  }
  for (int i = 0; i < HIST_SLOTS; i++) if (hist[i].id == id) return &hist[i];
  if (!create) return nullptr;
  for (int i = 0; i < HIST_SLOTS; i++) {
    const Block *b = hist[i].id.length() ? findBlock(hist[i].id) : nullptr;
    if (!b || !histWanted(*b)) {
      hist[i].id = id;
      hist[i].sHead = hist[i].sCount = hist[i].lHead = hist[i].lCount = 0;
      hist[i].acc = 0;
      hist[i].accN = 0;
      return &hist[i];
    }
  }
  return nullptr;
}
static void historyTick(uint32_t now) {
  bool doShort = now - histShortMs >= 10000UL || histShortMs == 0;
  bool doLong = now - histLongMs >= 300000UL;
  if (!doShort) return;
  histShortMs = now;
  if (doLong) histLongMs = now;
  for (int i = 0; i < liveCount; i++) {
    const Block *b = findBlock(lives[i].id);
    if (!b || !histWanted(*b)) continue;
    bool isOut = histIsOutput(*b);
    if (!isOut && !(lives[i].flags & HasTemp)) continue;
    if (!isOut) datalogOffer(*b, lives[i].valid ? lives[i].temp : NAN);
    HistSeries *h = histSlot(lives[i].id, true);
    if (!h) continue;
    float v;
    if (isOut) v = (lives[i].flags & HasOut) ? lives[i].out : (lives[i].output ? 100.0f : 0.0f);
    else v = lives[i].valid ? lives[i].temp : NAN;
    h->s[h->sHead] = f2h(v);
    h->sHead = (h->sHead + 1) % HIST_SHORT;
    if (h->sCount < HIST_SHORT) h->sCount++;
    if (!isnan(v)) { h->acc += v; h->accN++; }
    if (doLong) {
      h->l[h->lHead] = f2h(h->accN ? h->acc / h->accN : NAN);
      h->lHead = (h->lHead + 1) % HIST_LONG;
      if (h->lCount < HIST_LONG) h->lCount++;
      h->acc = 0;
      h->accN = 0;
    }
  }
}
bool engineWriteHistory(const String &id, bool longRange, JsonObject out) {
  HistSeries *h = histSlot(id, false);
  out["step"] = longRange ? 300 : 10;
  // stáří posledního bodu v sekundách — podle něj UI napasuje řadu na hodiny dne
  out["age"] = (millis() - (longRange ? histLongMs : histShortMs)) / 1000UL;
  JsonArray arr = out["values"].to<JsonArray>();
  if (!h) return false;
  int len = longRange ? HIST_LONG : HIST_SHORT;
  int count = longRange ? h->lCount : h->sCount;
  int head = longRange ? h->lHead : h->sHead;
  const uint16_t *buf = longRange ? h->l : h->s;
  for (int k = 0; k < count; k++) {
    float v = h2f(buf[(head - count + k + len) % len]);
    if (isnan(v)) arr.add(nullptr);
    else arr.add(roundf(v * 10.0f) / 10.0f);
  }
  return true;
}

/* ---------- Hlášení pro panel „Palubní deska“ ----------
 * Zapíše do žurnálu, když se výstup zapne/vypne nebo čidlo přestane / znovu začne odpovídat.
 * Stmívání (PWM) se nehlásí — mění se plynule. Čidlo musí mlčet aspoň 30 s, ať nehlásíme každé zaváhání. */
#define EV_SLOTS 24
struct EvMem { String id; int8_t on; int8_t valid; uint32_t badSince; };
static EvMem evMem[EV_SLOTS];
static uint32_t evStartMs = 0;
static void evPush(const char *type, const String &name, const char *what) {
  String m = name + " " + what;
  journalPush(type, m.c_str());
  wsBroadcastJournal();
}
static EvMem *evSlot(const String &id) {
  for (int i = 0; i < EV_SLOTS; i++) if (evMem[i].id == id) return &evMem[i];
  for (int i = 0; i < EV_SLOTS; i++) {
    if (!evMem[i].id.length() || !findBlock(evMem[i].id)) {
      evMem[i].id = id; evMem[i].on = -1; evMem[i].valid = -1; evMem[i].badSince = 0;
      return &evMem[i];
    }
  }
  return nullptr;
}
static void eventsTick(uint32_t now) {
  if (!evStartMs) evStartMs = now ? now : 1;
  bool settled = now - evStartMs > 20000UL;  // po startu nejdřív nech čidla rozběhnout
  for (int i = 0; i < liveCount; i++) {
    const Block *b = findBlock(lives[i].id);
    if (!b) continue;
    bool sw = b->kind == Kind::DigitalOut || b->kind == Kind::DigitalSchedule || b->kind == Kind::Thermostat || b->kind == Kind::Buzzer;
    bool sens = b->kind == Kind::Sensor || b->kind == Kind::Temperature;
    if (!sw && !sens) continue;
    EvMem *m = evSlot(b->id);
    if (!m) continue;
    if (sw) {
      int8_t on = lives[i].output ? 1 : 0;
      if (b->kind == Kind::Buzzer) {
        if (m->on == 0 && on && settled) evPush("out", b->name, L("pípá.", "beeps."));
      } else if (b->kind == Kind::DigitalOut && b->pulseMs > 0) {
        if (m->on == 0 && on && settled) evPush("out", b->name, L("cvaknuto.", "clicked."));
      } else if (m->on >= 0 && on != m->on && settled) evPush("out", b->name, on ? L("zapnuto.", "on.") : L("vypnuto.", "off."));
      m->on = on;
    } else {
      bool ok = lives[i].valid;
      if (ok) {
        if (m->valid == 0 && settled) evPush("ok", b->name, L("zase měří.", "is measuring again."));
        m->valid = 1;
        m->badSince = 0;
      } else {
        if (!m->badSince) m->badSince = now ? now : 1;
        if (m->valid != 0 && now - m->badSince > 30000UL && settled) {
          if (m->valid == 1) evPush("sensor", b->name, L("přestalo odpovídat.", "stopped responding."));
          m->valid = 0;
        } else if (m->valid < 0 && now - m->badSince > 30000UL) {
          m->valid = 0;  // od startu nikdy neměřilo — nehlásíme, ukáže to kontrola zdraví
        }
      }
    }
  }
}

void engineWriteState(JsonObject blocks) {
  for (int i = 0; i < liveCount; i++) {
    Live &lv = lives[i];
    JsonObject o = blocks[lv.id.c_str()].to<JsonObject>();
    if (lv.flags & HasOut) o["out"] = roundf(lv.out * 10.0f) / 10.0f;
    if (lv.flags & HasTemp) {
      o["valid"] = lv.valid;
      if (lv.valid) o["temp"] = roundf(lv.temp * 10.0f) / 10.0f;
      // malá čísla (napětí pro kalibraci) na tisíciny, velká (litry, surová váha) na desetiny
      if (lv.hasExtra) o["extra"] = fabsf(lv.extra) < 100.0f ? roundf(lv.extra * 1000.0f) / 1000.0f : roundf(lv.extra * 10.0f) / 10.0f;
    }
    if (lv.flags & HasOutput) o["output"] = lv.output;
    const Block *src = findBlock(lv.id);
    if (src && src->kind == Kind::DigitalOut && src->autoOffSec > 0 && src->pulseMs <= 0) {
      AutoOffMem *am = autoOffOf(lv.id, false);
      if (am) {
        o["offs"] = am->offs;
        if (lv.output && !am->expired) {
          uint32_t gone = millis() - am->at;
          uint32_t total = (uint32_t)src->autoOffSec * 1000UL;
          o["offIn"] = gone >= total ? 0 : (total - gone + 999) / 1000;
        }
      }
    }
    if (src && src->kind == Kind::DigitalOut && src->dayMaxMin > 0 && src->pulseMs <= 0) {
      DayMem *dm = dayOf(lv.id, false);
      o["dayMin"] = dm ? roundf(dm->onMs / 6000.0f) / 10.0f : 0;
      if (dayHit(*src)) o["dayHit"] = true;
    }
    if (src && src->feedPause && feedActive()) o["fed"] = true;
    if (src && src->kind == Kind::Rule) o["valid"] = lv.valid;
    if (src) {
      RunTimer t;
      String rid;
      if (blockTimer(*src, t, &rid)) {
        JsonObject tj = o["timer"].to<JsonObject>();
        tj["left"] = (t.leftMs + 999) / 1000;
        tj["total"] = (t.totalMs + 999) / 1000;
        tj["on"] = t.on;
        tj["kind"] = t.kind;
        if (rid.length() && rid != lv.id) tj["rule"] = rid;
      }
    }
    if (src && src->kind == Kind::Notify) {
      o["sent"] = notifySentCount(lv.id);
      o["code"] = notifyLastCode(lv.id);
    }
    if (lv.flags & HasManual) o["manual"] = lv.manual;
    if (src && isMotionKind(src->kind)) o["target"] = roundf(motionTarget(lv.id) * 10.0f) / 10.0f;
    if (src && src->kind == Kind::Stepper) {
      o["homed"] = stepHomed(lv.id);
      int h = stepHoming(lv.id);
      if (h) o["homing"] = h;
    }
    if (src && src->kind == Kind::PwmGroup) {
      const char *gm = src->mode.length() ? src->mode.c_str() : "scheduled";
      o["mode"] = gm;
    }
    if (lv.flags & HasRgb) {
      o["r"] = lv.rgbR;
      o["g"] = lv.rgbG;
      o["b"] = lv.rgbB;
      char hex[16];
      snprintf(hex, sizeof(hex), "#%02x%02x%02x", lv.rgbR, lv.rgbG, lv.rgbB);
      o["hex"] = hex;
      if (src && src->kind == Kind::BoardRgb) {
        o["rgbEffect"] = src->rgbEffect;
        o["address"] = src->pixelIndex;
        o["pixelCount"] = src->pixelCount;
        o["pixelAll"] = src->rgbAll;
        o["brightness"] = src->rgbBrightness;
      }
    }
  }
}
