#include "journal.h"
#include "web.h"

#include <LittleFS.h>
#include <time.h>

namespace {

struct Entry {
  uint32_t ts;
  char type[16];
  char msg[96];
};

// Pole je na haldě, ne ve statické RAM: na ESP32-S2 s jádrem 3.x se statické proměnné
// jinak nevejdou do oblasti DRAM (halda po startu dostane i paměť, kterou linker nemá).
static Entry (&ring)[48] = *new Entry[1][48]();
static int ringHead = 0;
static int ringCount = 0;
static uint32_t lastSave = 0;
static bool dirty = false;

static void pushOne(const char *type, const char *msg, uint32_t ts = 0) {
  Entry &e = ring[ringHead];
  // ts ze souboru zachováme — jinak by po restartu měla všechna hlášení čas startu
  e.ts = ts ? ts : (time(nullptr) > 100000 ? (uint32_t)time(nullptr) : millis() / 1000);
  strncpy(e.type, type ? type : "info", sizeof(e.type) - 1);
  e.type[sizeof(e.type) - 1] = 0;
  strncpy(e.msg, msg ? msg : "", sizeof(e.msg) - 1);
  e.msg[sizeof(e.msg) - 1] = 0;
  ringHead = (ringHead + 1) % 48;
  if (ringCount < 48) ringCount++;
}

}  // namespace

void journalInit() {
  // exists() na některých VFS loguje open() error — radši zkus otevřít a tiše skonči
  File f = LittleFS.open("/journal.json", "r");
  if (!f) return;
  JsonDocument doc;
  if (deserializeJson(doc, f)) return;
  JsonArray arr = doc["items"].as<JsonArray>();
  if (arr.isNull()) return;
  ringHead = ringCount = 0;
  for (JsonObject o : arr) {
    if (ringCount >= 48) break;
    char buf[96];
    snprintf(buf, sizeof(buf), "%s", o["msg"] | "");
    pushOne(o["type"] | "info", buf, o["ts"] | 0u);
  }
}

void journalPush(const char *type, const char *msg) {
  stateLock();  // píše web i automatika (zámek je rekurzivní)
  pushOne(type, msg);
  dirty = true;
  stateUnlock();
}

void journalWriteJson(JsonArray arr, int maxItems) {
  if (maxItems < 1) maxItems = 1;
  if (maxItems > 48) maxItems = 48;
  int start = ringCount < 48 ? 0 : ringHead;
  int n = ringCount < maxItems ? ringCount : maxItems;
  for (int i = 0; i < n; i++) {
    int ix = (start + ringCount - n + i) % 48;
    if (ix < 0) ix += 48;
    JsonObject o = arr.add<JsonObject>();
    o["ts"] = ring[ix].ts;
    o["type"] = ring[ix].type;
    o["msg"] = ring[ix].msg;
  }
}

void journalPersist() {
  if (!LittleFS.begin(false)) return;
  JsonDocument doc;
  JsonArray arr = doc["items"].to<JsonArray>();
  journalWriteJson(arr, 48);
  File f = LittleFS.open("/journal.json", FILE_WRITE);
  if (!f) return;
  serializeJson(doc, f);
  f.close();
  dirty = false;
}

void journalLoop() {
  if (ringCount == 0 || !dirty) return;  // zapisuj jen novinky — šetří flash
  uint32_t now = millis();
  if (now - lastSave < 15000) return;
  lastSave = now;
  journalPersist();
}