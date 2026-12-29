#include "doser.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include "expander.h"

struct DoseJob {
  String id;
  float mlLeft;
  uint32_t startMs;  // od kdy čerpadlo běží
  uint32_t runMs;    // jak dlouho má běžet (odečet millis() přežije přetečení po ~49 dnech)
  bool active;
  // kam čerpadlo zapnula — po změně návrhu (smazaná karta, jiný pin) ho musí jít vypnout
  int pin = -1;
  bool activeLow = false;
  String expId;
  int ch = 0;
};

struct DoseLog {
  uint32_t t;
  String id;
  float ml;
};

static DoseJob jobs[4];
// Na haldě, ne ve statické RAM — viz poznámka u ring v journal.cpp (ESP32-S2, jádro 3.x).
static DoseLog (&logs)[32] = *new DoseLog[1][32]();
static int logCount = 0;
static float todayMl[32];
static String todayIds[32];
static int todayCount = 0;
static int todayYday = -1;

static const Block *findDoser(const String &id) {
  for (auto &b : gCfg.blocks) if (b.id == id && b.kind == Kind::Doser) return &b;
  return nullptr;
}

static float *todayOf(const String &id) {
  for (int i = 0; i < todayCount; i++) if (todayIds[i] == id) return &todayMl[i];
  if (todayCount >= 32) return nullptr;
  todayIds[todayCount] = id;
  todayMl[todayCount] = 0;
  return &todayMl[todayCount++];
}

static void dayRoll() {
  time_t now = time(nullptr);
  struct tm ti;
  localtime_r(&now, &ti);
  if (todayYday == ti.tm_yday) return;
  todayYday = ti.tm_yday;
  todayCount = 0;
}

static void pushLog(const String &id, float ml) {
  if (logCount >= 32) {
    for (int i = 1; i < 32; i++) logs[i - 1] = logs[i];
    logCount = 31;
  }
  logs[logCount++] = { (uint32_t)time(nullptr), id, ml };
  if (!LittleFS.begin(true)) return;
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  int start = logCount > 24 ? logCount - 24 : 0;
  for (int i = start; i < logCount; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["t"] = logs[i].t;
    o["id"] = logs[i].id;
    o["ml"] = roundf(logs[i].ml * 10.0f) / 10.0f;
  }
  File f = LittleFS.open("/dose.json", "w");
  if (f) {
    serializeJson(doc, f);
    f.close();
  }
}

static void writeRaw(int pin, bool activeLow, const String &expId, int ch, bool on) {
  if (expId.length()) {
    for (auto &x : gCfg.blocks)
      if (x.id == expId && x.kind == Kind::I2cExpander) { expanderWrite(x, ch >= 0 ? ch : 0, on, activeLow); return; }
    return;
  }
  if (pin >= 0) outPinInit(pin, (on ^ activeLow) ? HIGH : LOW);  // úroveň dřív než výstup — bez zákmitu
}
static void writeOut(const Block &b, bool on) {
  writeRaw(b.pin, b.activeLow, b.expanderId, b.channel, on);
}
static void jobOff(DoseJob &j) {
  if (j.active) {
    if (j.expId.length()) expanderOffNow(j.expId, j.ch >= 0 ? j.ch : 0, j.activeLow);  // i když expandér z návrhu zmizel
    else writeRaw(j.pin, j.activeLow, j.expId, j.ch, false);
  }
  j = DoseJob();
}

void doserBegin() {
  // čerpadla po startu vypnutá (i aktivní LOW) — jinak by do prvního zápisu mohla běžet
  for (auto &b : gCfg.blocks) if (b.kind == Kind::Doser) writeOut(b, false);
  if (!LittleFS.begin(true)) return;
  if (!LittleFS.exists("/dose.json")) return;
  File f = LittleFS.open("/dose.json", "r");
  if (!f) return;
  JsonDocument doc;
  if (deserializeJson(doc, f)) return;
  logCount = 0;
  for (JsonObject o : doc.as<JsonArray>()) {
    if (logCount >= 32) break;
    logs[logCount].t = o["t"] | 0;
    logs[logCount].id = String((const char *)(o["id"] | ""));
    logs[logCount].ml = o["ml"] | 0.0f;
    logCount++;
  }
}

void doserStopChanged() {
  // Uložený návrh: dávka, jejíž čerpadlo zůstalo stejné, běží dál; jinak se čerpadlo VYPNE
  // (dřív se dávka jen zapomněla a čerpadlo mohlo běžet, dokud nevyčerpalo nádrž).
  // Volá se PŘED expanderRebind — vypíná se ještě starým zapojením expandéru.
  for (int i = 0; i < 4; i++) {
    if (!jobs[i].active) { jobs[i] = DoseJob(); continue; }
    const Block *b = findDoser(jobs[i].id);
    const Block *ex = nullptr;
    if (b && b->expanderId.length())
      for (auto &x : gCfg.blocks) if (x.id == b->expanderId && x.kind == Kind::I2cExpander) ex = &x;
    bool same = b && b->pin == jobs[i].pin && b->activeLow == jobs[i].activeLow && b->expanderId == jobs[i].expId && b->channel == jobs[i].ch &&
                (!b->expanderId.length() || ex);
    if (!same) jobOff(jobs[i]);
  }
}

void doserRebind() {
  doserStopChanged();
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Doser) continue;
    bool running = false;
    for (int i = 0; i < 4; i++) if (jobs[i].active && jobs[i].id == b.id) running = true;
    if (!running) writeOut(b, false);
  }
}

bool doserRequest(const String &id, float ml) {
  const Block *b = findDoser(id);
  if (!b || ml <= 0) return false;
  float rate = b->scale > 0.01f ? b->scale : 1.0f;
  dayRoll();
  float *used = todayOf(id);
  if (!used) return false;
  float maxDay = b->kh > 0.1f ? b->kh : 100000.0f;
  if (*used + ml > maxDay) return false;
  // volné místo: dokončené dávky se uvolní (dřív po 4 dávkách dávkovač ztichl až do restartu)
  int slot = -1;
  for (int i = 0; i < 4; i++) {
    if (jobs[i].active && jobs[i].id == id) return false;  // tohle čerpadlo už dávkuje
    if (!jobs[i].active && slot < 0) slot = i;
  }
  if (slot < 0) return false;
  jobs[slot].id = id;
  jobs[slot].mlLeft = ml;
  jobs[slot].active = true;
  jobs[slot].startMs = millis();
  jobs[slot].runMs = (uint32_t)(ml / rate * 1000.0f);
  jobs[slot].pin = b->pin;
  jobs[slot].activeLow = b->activeLow;
  jobs[slot].expId = b->expanderId;
  jobs[slot].ch = b->channel;
  writeOut(*b, true);
  *used += ml;
  pushLog(id, ml);
  return true;
}

void doserTick(uint32_t now) {
  dayRoll();
  for (int i = 0; i < 4; i++) {
    if (!jobs[i].active) continue;
    const Block *b = findDoser(jobs[i].id);
    if (!b) {
      jobOff(jobs[i]);
      continue;
    }
    if (now - jobs[i].startMs >= jobs[i].runMs) {
      jobOff(jobs[i]);
    } else {
      writeOut(*b, true);
    }
  }
}

void doserWriteHistory(JsonArray &out) {
  int start = logCount > 24 ? logCount - 24 : 0;
  for (int i = start; i < logCount; i++) {
    JsonObject o = out.add<JsonObject>();
    o["t"] = logs[i].t;
    o["id"] = logs[i].id;
    o["ml"] = roundf(logs[i].ml * 10.0f) / 10.0f;
  }
}