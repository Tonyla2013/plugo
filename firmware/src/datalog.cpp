#include "datalog.h"
#include "lang.h"

#include <LittleFS.h>
#include <math.h>
#include <time.h>

#include "journal.h"

/* Soubor: hlavička 20 B (magic, every, cap, head, count) + cap × 8 B (unix čas, float). */
static const uint32_t kMagic = 0x474F4C45;  // "ELOG"
static const int kHead = 20;
static const int kRec = 8;
static const int kSlots = 16;
static const int kBuf = 16;
static const uint32_t kFlushMs = 3600000UL;
static const char *kDir = "/log";

struct LogRec { uint32_t t; float v; };
struct LogSer {
  String id;
  uint32_t every = 0, cap = 0;
  double acc = 0;
  uint32_t n = 0;            // počet hodnot v intervalu (uint16 by při častém volání přetekl)
  uint32_t startMs = 0;      // začátek právě sčítaného intervalu
  uint32_t lastFlushMs = 0;
  LogRec buf[kBuf];
  uint8_t bn = 0;
  bool ready = false;        // soubor existuje a sedí
};
// Pole je na haldě, ne ve statické RAM: na ESP32-S2 s jádrem 3.x se statické proměnné
// jinak nevejdou do oblasti DRAM (halda po startu dostane i paměť, kterou linker nemá).
static LogSer (&ser)[kSlots] = *new LogSer[1][kSlots]();

static bool timeOk() { return time(nullptr) > 1700000000; }
static String pathFor(const String &id) { return String(kDir) + "/" + id + ".bin"; }

bool datalogWanted(const Block &b) {
  return (b.kind == Kind::Sensor || b.kind == Kind::Temperature || b.kind == Kind::AnalogChannel) && b.logEvery > 0 && b.logKeep > 0;
}
static uint32_t capFor(const Block &b) {
  uint64_t c = (uint64_t)b.logKeep * 86400ULL / (uint64_t)b.logEvery;
  return c < 2 ? 2 : (c > 600000 ? 600000 : (uint32_t)c);
}
static LogSer *find(const String &id) {
  for (auto &s : ser) if (s.ready && s.id == id) return &s;
  return nullptr;
}

struct Hdr { uint32_t magic, every, cap, head, count; };
static bool readHdr(File &f, Hdr &h) {
  f.seek(0);
  return f.read((uint8_t *)&h, sizeof(h)) == sizeof(h) && h.magic == kMagic && h.cap > 0 && h.head < h.cap && h.count <= h.cap;
}

/** Založí soubor plné velikosti (místo se zabere hned, ať se pak nic nepřekvapí). */
static bool createFile(const String &path, uint32_t every, uint32_t cap) {
  size_t need = kHead + (size_t)cap * kRec;
  size_t freeB = LittleFS.totalBytes() > LittleFS.usedBytes() ? LittleFS.totalBytes() - LittleFS.usedBytes() : 0;
  if (need + 16384 > freeB) return false;  // nech rezervu pro nastavení a žurnál
  File f = LittleFS.open(path, "w");
  if (!f) return false;
  Hdr h{kMagic, every, cap, 0, 0};
  f.write((const uint8_t *)&h, sizeof(h));
  uint8_t zero[256] = {0};
  size_t left = (size_t)cap * kRec;
  while (left) {
    size_t n = left > sizeof(zero) ? sizeof(zero) : left;
    if (f.write(zero, n) != n) { f.close(); LittleFS.remove(path); return false; }
    left -= n;
  }
  f.close();
  return true;
}

static void flush(LogSer &s) {
  if (!s.bn) return;
  File f = LittleFS.open(pathFor(s.id), "r+");
  if (!f) { s.bn = 0; return; }
  Hdr h;
  if (!readHdr(f, h)) { f.close(); s.bn = 0; return; }
  for (int i = 0; i < s.bn; i++) {
    f.seek(kHead + h.head * kRec);
    f.write((const uint8_t *)&s.buf[i], kRec);
    h.head = (h.head + 1) % h.cap;
    if (h.count < h.cap) h.count++;
  }
  f.seek(0);
  f.write((const uint8_t *)&h, sizeof(h));
  f.close();
  s.bn = 0;
  s.lastFlushMs = millis();
}

void datalogFlushAll() {
  for (auto &s : ser) if (s.ready) flush(s);
}

void datalogRebind() {
  datalogFlushAll();
  LittleFS.mkdir(kDir);
  // 1) připrav řady pro všechna čidla se záznamem
  bool used[kSlots] = {false};
  static LogSer (&next)[kSlots] = *new LogSer[1][kSlots]();  // ~3 kB — ne na zásobníku (ukládání návrhu) ani ve statické RAM (S2)
  for (auto &x : next) x = LogSer();
  int k = 0;
  for (auto &b : gCfg.blocks) {
    if (!datalogWanted(b) || k >= kSlots) continue;
    uint32_t every = (uint32_t)b.logEvery, cap = capFor(b);
    String path = pathFor(b.id);
    bool ok = false;
    if (LittleFS.exists(path)) {
      File f = LittleFS.open(path, "r");
      Hdr h;
      ok = f && readHdr(f, h) && h.every == every && h.cap == cap;
      if (f) f.close();
      if (!ok) LittleFS.remove(path);  // jiný interval / délka → začni znovu
    }
    if (!ok) ok = createFile(path, every, cap);
    if (!ok) {
      String m = L("Záznam „", "The log “") + b.name + L("“ se do paměti nevejde — zkrať dobu uchování.", "” doesn't fit in memory — shorten how long it is kept.");
      journalPush("log", m.c_str());
      continue;
    }
    LogSer &s = next[k++];
    s.id = b.id;
    s.every = every;
    s.cap = cap;
    s.ready = true;
    s.startMs = millis();
    s.lastFlushMs = millis();
    // rozpracovaný průměr ze staré řady zachovej
    for (int i = 0; i < kSlots; i++) {
      if (!used[i] && ser[i].ready && ser[i].id == b.id && ser[i].every == every) {
        s.acc = ser[i].acc; s.n = ser[i].n; s.startMs = ser[i].startMs;
        used[i] = true;
      }
    }
  }
  for (int i = 0; i < kSlots; i++) ser[i] = next[i];
  // 2) smaž soubory čidel, která už záznam nemají
  File dir = LittleFS.open(kDir);
  if (!dir) return;
  std::vector<String> drop;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String name = f.name();
    int slash = name.lastIndexOf('/');
    if (slash >= 0) name = name.substring(slash + 1);
    f.close();
    if (!name.endsWith(".bin")) continue;
    String id = name.substring(0, name.length() - 4);
    if (!find(id)) drop.push_back(String(kDir) + "/" + name);
  }
  dir.close();
  for (auto &p : drop) LittleFS.remove(p);
}

void datalogOffer(const Block &b, float value) {
  LogSer *s = find(b.id);
  if (!s) return;
  uint32_t now = millis();
  if (!isnan(value)) { s->acc += value; s->n++; }
  if (now - s->startMs < s->every * 1000UL) return;
  s->startMs = now;
  if (s->n && timeOk()) {
    s->buf[s->bn++] = {(uint32_t)time(nullptr), (float)(s->acc / s->n)};
  }
  s->acc = 0;
  s->n = 0;
  if (s->bn >= kBuf || (s->bn && now - s->lastFlushMs >= kFlushMs)) flush(*s);
}

bool datalogEach(const String &id, void (*fn)(uint32_t t, float v, void *ctx), void *ctx) {
  LogSer *s = find(id);
  if (!s) return false;
  File f = LittleFS.open(pathFor(id), "r");
  if (f) {
    Hdr h;
    if (readHdr(f, h)) {
      uint32_t start = (h.head + h.cap - h.count) % h.cap;
      LogRec chunk[32];
      uint32_t done = 0;
      while (done < h.count) {
        uint32_t idx = (start + done) % h.cap;
        uint32_t run = h.cap - idx;  // do konce souboru bez zalomení
        if (run > h.count - done) run = h.count - done;
        if (run > 32) run = 32;
        f.seek(kHead + idx * kRec);
        size_t got = f.read((uint8_t *)chunk, run * kRec) / kRec;  // zkrácené čtení → jen celé záznamy, ne paměť zásobníku
        for (uint32_t i = 0; i < got; i++) fn(chunk[i].t, chunk[i].v, ctx);
        if (got < run) break;
        done += run;
      }
    }
    f.close();
  }
  for (int i = 0; i < s->bn; i++) fn(s->buf[i].t, s->buf[i].v, ctx);  // ještě nezapsané
  return true;
}

int datalogSlice(const String &id, uint32_t pos, uint32_t *t, float *v, int max) {
  LogSer *s = find(id);
  if (!s || max <= 0) return 0;
  int n = 0;
  uint32_t count = 0;
  File f = LittleFS.open(pathFor(id), "r");
  if (f) {
    Hdr h;
    if (readHdr(f, h)) {
      count = h.count;
      uint32_t start = (h.head + h.cap - h.count) % h.cap;
      LogRec chunk[32];
      while (n < max && pos + n < h.count) {
        uint32_t idx = (start + pos + n) % h.cap;
        uint32_t run = h.cap - idx;
        if (run > h.count - pos - n) run = h.count - pos - n;
        if (run > (uint32_t)(max - n)) run = max - n;
        if (run > 32) run = 32;
        f.seek(kHead + idx * kRec);
        size_t got = f.read((uint8_t *)chunk, run * kRec) / kRec;
        for (size_t i = 0; i < got; i++) { t[n] = chunk[i].t; v[n] = chunk[i].v; n++; }
        if (got < run) { f.close(); return n; }
      }
    }
    f.close();
  }
  // za souborem ještě nezapsané hodnoty v paměti
  while (n < max && pos + n >= count && pos + n - count < (uint32_t)s->bn) {
    const auto &r = s->buf[pos + n - count];
    t[n] = r.t; v[n] = r.v; n++;
  }
  return n;
}

struct Decim {
  uint32_t from, per, seen;
  JsonArray arr;
  double acc; uint32_t accT; uint32_t accN;
};
static void decimCount(uint32_t t, float, void *c) {
  Decim *d = (Decim *)c;
  if (t >= d->from) d->seen++;
}
static void decimAdd(uint32_t t, float v, void *c) {
  Decim *d = (Decim *)c;
  if (t < d->from) return;
  d->acc += v; d->accT = t; d->accN++;
  if (d->accN >= d->per) {
    JsonArray p = d->arr.add<JsonArray>();
    p.add(d->accT);
    p.add(roundf((float)(d->acc / d->accN) * 100.0f) / 100.0f);
    d->acc = 0; d->accN = 0;
  }
}

bool datalogWriteJson(const String &id, uint32_t from, int maxPts, JsonObject out) {
  LogSer *s = find(id);
  if (!s) return false;
  out["every"] = s->every;
  out["cap"] = s->cap;
  out["now"] = timeOk() ? (uint32_t)time(nullptr) : 0;
  Decim d{from, 1, 0, out["points"].to<JsonArray>(), 0, 0, 0};
  datalogEach(id, decimCount, &d);
  out["count"] = d.seen;
  if (maxPts < 10) maxPts = 10;
  d.per = (d.seen + maxPts - 1) / maxPts;
  if (d.per < 1) d.per = 1;
  out["per"] = d.per;
  datalogEach(id, decimAdd, &d);
  if (d.accN) {
    JsonArray p = d.arr.add<JsonArray>();
    p.add(d.accT);
    p.add(roundf((float)(d.acc / d.accN) * 100.0f) / 100.0f);
  }
  return true;
}

bool datalogClear(const String &id) {
  LogSer *s = find(id);
  if (!s) return false;
  s->bn = 0;
  File f = LittleFS.open(pathFor(id), "r+");
  if (!f) return false;
  Hdr h;
  if (readHdr(f, h)) {
    h.head = 0;
    h.count = 0;
    f.seek(0);
    f.write((const uint8_t *)&h, sizeof(h));
  }
  f.close();
  return true;
}

void datalogStats(JsonObject out) {
  out["total"] = LittleFS.totalBytes();
  out["used"] = LittleFS.usedBytes();
  out["time"] = timeOk();
  JsonArray arr = out["logs"].to<JsonArray>();
  for (auto &s : ser) {
    if (!s.ready) continue;
    JsonObject o = arr.add<JsonObject>();
    o["id"] = s.id;
    o["bytes"] = kHead + s.cap * kRec;
    File f = LittleFS.open(pathFor(s.id), "r");
    Hdr h;
    o["count"] = (f && readHdr(f, h)) ? h.count + s.bn : s.bn;
    if (f) f.close();
  }
}
