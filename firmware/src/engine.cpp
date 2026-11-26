#include "engine.h"

#include "sensors.h"

#include <DallasTemperature.h>
#include <OneWire.h>
#include <math.h>

enum LiveFlag : uint8_t {
  HasOut = 1,
  HasTemp = 2,
  HasOutput = 4,
  HasManual = 8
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

static Live lives[32];
static int liveCount = 0;
static ThermoMem thermos[32];
static int thermoCount = 0;
static Bus buses[4];
static int busCount = 0;
static PwmBind bound[16];
static int boundCount = 0;
static int lastDuty[64];
static int lastLevel[64];
static bool levelKnown[64];
static String hwSig;
static bool kick = true;
static uint32_t lastTick = 0;

enum class ClockSource : uint8_t { None, Manual, Ntp };
static ClockSource clockSource = ClockSource::None;
static int32_t clockBaseSod = 0;
static uint32_t clockBaseMs = 0;

static bool ntpReady() { return time(nullptr) > 1700000000; }

int engineSecondOfDay() {
  if (clockSource == ClockSource::Manual) {
    int32_t sod = clockBaseSod + (int32_t)((millis() - clockBaseMs) / 1000);
    sod %= 86400;
    if (sod < 0) sod += 86400;
    return (int)sod;
  }
  if (ntpReady()) {
    clockSource = ClockSource::Ntp;
    time_t now = time(nullptr);
    struct tm ti;
    localtime_r(&now, &ti);
    return ti.tm_hour * 3600 + ti.tm_min * 60 + ti.tm_sec;
  }
  return -1;
}

const char *engineTimeSource() {
  if (clockSource == ClockSource::Manual) return "manual";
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

static bool scheduleOn(const std::vector<Window> &windows, int minute) {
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
  for (int i = 0; i < boundCount; i++) ledcDetachPin(bound[i].pin);
  boundCount = 0;
  for (int i = 0; i < 64; i++) {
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
  releaseAll();
  int channel = 0;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::PwmCurve && b.kind != Kind::PwmMap) continue;
    if (boundCount >= 16 || b.pin < 0) continue;
    int freq = b.freq < 100 ? 5000 : b.freq;
    if (ledcSetup(channel, freq, 12) <= 0) {
      Serial.printf("PWM GPIO %d nejde\n", b.pin);
      continue;
    }
    ledcAttachPin(b.pin, channel);
    bound[boundCount++] = {b.pin, freq, channel};
    channel++;
  }
  setupBuses();
  sensorsRebind();
}

void engineNoteConfig() {
  String sig = signature();
  if (sig != hwSig) {
    hwSig = sig;
    rebind();
  }
  kick = true;
}

static int channelOf(int pin) {
  for (int i = 0; i < boundCount; i++) if (bound[i].pin == pin) return bound[i].channel;
  return -1;
}

static void writePwm(int pin, float percent, bool invert) {
  int channel = channelOf(pin);
  if (channel < 0) return;
  float p = clampRange(percent, 0, 100);
  if (invert) p = 100.0f - p;
  int duty = (int)(p / 100.0f * 4095.0f + 0.5f);
  if (lastDuty[pin] == duty) return;
  lastDuty[pin] = duty;
  ledcWrite(channel, duty);
}

static void writeDig(int pin, bool logicalOn, bool activeLow) {
  if (pin < 0 || pin > 48) return;
  int level = (logicalOn ^ activeLow) ? 1 : 0;
  if (levelKnown[pin] && lastLevel[pin] == level) return;
  pinMode(pin, OUTPUT);
  digitalWrite(pin, level ? HIGH : LOW);
  levelKnown[pin] = true;
  lastLevel[pin] = level;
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
  if (b.kind == Kind::Temperature) return tempOf(b, simSeconds, temp, valid);
  temp = 0;
  valid = false;
  return false;
}

static const Block *findBlock(const String &id) {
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
  return false;
}

static int conditionHit(const Cond &c) {
  const Block *src = findBlock(c.id);
  Live *lv = liveById(c.id);
  if (!src || !lv) return -1;
  float n = 0;
  if (!readingOf(*src, *lv, n)) return -1;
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
  const Block *target = findBlock(a.id);
  Live *lv = liveById(a.id);
  if (!target || !lv) return;
  bool pwm = target->kind == Kind::PwmCurve || target->kind == Kind::PwmMap;
  bool dig = target->kind == Kind::DigitalOut || target->kind == Kind::DigitalSchedule;
  if (!pwm && !dig) return;
  if (target->manual && (pwm || target->kind == Kind::DigitalSchedule)) return;
  if (a.act == "own") return;
  if (a.act == "pwm" && pwm) {
    lv->out = clampRange(a.value, 0, 100);
    lv->flags = (uint8_t)(lv->flags | HasOut);
    writePwm(target->pin, lv->out, target->invert);
  } else if ((a.act == "on" || a.act == "off") && dig) {
    lv->output = a.act == "on";
    lv->flags = (uint8_t)(lv->flags | HasOutput);
    writeDig(target->pin, lv->output, target->activeLow);
  }
}

struct Latch {
  String id;
  bool q;
};
static Latch latches[32];
static int latchCount = 0;

static bool *latchOf(const String &id) {
  for (int i = 0; i < latchCount; i++) if (latches[i].id == id) return &latches[i].q;
  if (latchCount >= 32) return nullptr;
  latches[latchCount].id = id;
  latches[latchCount].q = false;
  return &latches[latchCount++].q;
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
    if (fn == "rs") {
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
    } else result = gateLevel(fn, bits, nbits);
    if (lv) {
      lv->valid = result >= 0;
      lv->output = result == 1;
      lv->flags = (uint8_t)(lv->flags | HasOutput);
    }
    if (result < 0) continue;
    const std::vector<Act> &acts = result == 1 ? rule.thenDo : rule.elseDo;
    for (auto &act : acts) applyAction(act);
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
  }
  clockSource = ClockSource::None;
  clockBaseSod = 0;
  clockBaseMs = millis();
  engineNoteConfig();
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
  if (!kick && now - lastTick < 100) return;
  kick = false;
  lastTick = now;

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
      lv.manual = b.manual;
      lv.out = clampRange(b.manual ? b.manualValue : (timeOk ? curveAt(b.points, minute) : 0), 0, 100);
      lv.flags = HasOut | HasManual;
      writePwm(b.pin, lv.out, b.invert);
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
        if (src && (src->kind == Kind::Temperature || src->kind == Kind::Sensor)) valueOf(*src, simSeconds, temp, valid);
        lv.temp = temp;
        lv.valid = valid;
        lv.out = valid ? clampRange(mapRange(temp, b.inMin, b.inMax, b.outMin, b.outMax), 0, 100) : 0;
      }
      writePwm(b.pin, lv.out, b.invert);
    } else if (b.kind == Kind::DigitalOut) {
      lv.output = b.on;
      lv.flags = HasOutput;
      writeDig(b.pin, lv.output, b.activeLow);
    } else if (b.kind == Kind::DigitalSchedule) {
      bool autoOn = timeOk && scheduleOn(b.windows, minuteInt);
      lv.manual = b.manual;
      lv.output = b.manual ? b.on : autoOn;
      lv.flags = HasOutput | HasManual;
      writeDig(b.pin, lv.output, b.activeLow);
    } else if (b.kind == Kind::Rule) {
      lv.output = false;
      lv.valid = false;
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
      lv.output = thermos[ti].on;
      lv.flags = HasTemp | HasOutput;
      writeDig(b.pin, lv.output, b.activeLow);
    }
  }
  liveCount = n;
  applyRules();

  static uint32_t lastOled = 0;
  if (now - lastOled >= 1000) {
    lastOled = now;
    String lines[8];
    int count = 0;
    lines[count++] = "ESP OS";
    for (int i = 0; i < liveCount && count < 8; i++) {
      const Block *block = findBlock(lives[i].id);
      if (!block || !block->pinned) continue;
      if (block->kind != Kind::Temperature && block->kind != Kind::Sensor) continue;
      String row = block->name;
      row += " ";
      if (lives[i].valid) {
        row += String(lives[i].temp, 1);
        row += sensorUnit(*block);
      } else row += "--";
      lines[count++] = row;
      if (lives[i].hasExtra && count < 8) {
        String co2 = "CO2 ";
        co2 += String(lives[i].extra, 1);
        lines[count++] = co2;
      }
    }
    sensorsPaint(lines, count);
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
      if (lv.hasExtra) o["extra"] = roundf(lv.extra * 10.0f) / 10.0f;
    }
    if (lv.flags & HasOutput) o["output"] = lv.output;
    const Block *src = findBlock(lv.id);
    if (src && src->kind == Kind::Rule) o["valid"] = lv.valid;
    if (lv.flags & HasManual) o["manual"] = lv.manual;
  }
}
