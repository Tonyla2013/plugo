#include "espnow_link.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <mbedtls/md.h>

#include "config.h"
#include "engine.h"
#include "sensors.h"

/* Paket: jedna karta = jeden paket (broadcast). Hlavička „EOS1“ + verze, aby se nemíchal s cizím ESP-NOW. */
struct __attribute__((packed)) Packet {
  char magic[4];     // "EOS1"
  uint8_t ver;       // 1
  uint8_t valid;     // 1 = hodnota platí
  uint8_t isOnOff;   // 1 = zapnuto/vypnuto (value 0/1)
  uint8_t pad;
  uint8_t src[6];    // stálá adresa čipu (eFuse) — rádio posílá z AP nebo STA, každé má jinou MAC
  uint8_t pad2[2];
  uint32_t group;    // otisk skupiny (0 = bez skupiny)
  float value;
  char dev[24];      // jméno desky
  char id[17];       // id karty na vysílající desce
  char name[33];     // jméno karty
  char unit[8];
  // ver 2 (karty ve skupině): podpis HMAC-SHA256 heslem skupiny — bez něj mohl kdokoli v dosahu
  // podvrhnout hodnotu čidla (termostat by topil podle cizího čísla). Počítadlo brání opakování starých paketů.
  uint32_t boot;     // náhodné číslo od startu odesílatele
  uint32_t seq;      // roste s každým paketem
  uint8_t tag[8];    // zkrácený HMAC všeho před ním
};
static const size_t kSignedLen = offsetof(Packet, tag);
static const size_t kV1Len = offsetof(Packet, boot);

struct Entry {
  bool used;
  uint8_t mac[6];
  char dev[24];
  char id[17];
  char name[33];
  char unit[8];
  float value;
  bool valid;
  bool onOff;
  uint32_t lastMs;
  uint32_t boot, seq;  // poslední přijatý podepsaný paket (proti opakování)
};

static const int MAX_ENTRIES = 32;
// Pole je na haldě, ne ve statické RAM: na ESP32-S2 s jádrem 3.x se statické proměnné
// jinak nevejdou do oblasti DRAM (halda po startu dostane i paměť, kterou linker nemá).
static Entry (&table)[MAX_ENTRIES] = *new Entry[1][MAX_ENTRIES]();
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static bool started = false;
static wifi_interface_t peerIf = WIFI_IF_STA;
static bool peerAdded = false;
static uint32_t lastSend = 0, lastCheck = 0, discoverUntil = 0;
static volatile uint32_t received = 0, foreign = 0;
static uint32_t sent = 0, sendFail = 0;
static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static uint32_t groupHash(const String &g) {
  if (!g.length()) return 0;
  uint32_t h = 2166136261u;  // FNV-1a
  for (size_t i = 0; i < g.length(); i++) h = (h ^ (uint8_t)g[i]) * 16777619u;
  return h ? h : 1;
}

// Skupina pro příjem: onRecv běží ve vlákně Wi‑Fi a nesmí sahat na gCfg (String se může zrovna přepisovat
// při ukládání návrhu → pád). Hash se přepočítá ve smyčce a příjem čte jen tohle číslo.
static volatile uint32_t rxGroup = 0;
static uint8_t rxKey[32];                // klíč skupiny (SHA-256 hesla) — přepočte se ve smyčce
static uint8_t txKey[32];
static uint32_t keyFor = 0, myBoot = 0, mySeq = 0;

static void deriveKey(const String &g, uint8_t out[32]) {
  String s = "plugo-espnow:" + g;
  mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t *)s.c_str(), s.length(), out);
}
static void signTag(const uint8_t key[32], const uint8_t *data, size_t len, uint8_t out[8]) {
  uint8_t full[32];
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, 32, data, len, full);
  memcpy(out, full, 8);
}

static void copyStr(char *dst, size_t n, const char *src) {
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
}

static void macStr(const uint8_t *m, char *out) {
  snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

static void baseMac(uint8_t out[6]) {
  uint64_t m = ESP.getEfuseMac();
  for (int i = 0; i < 6; i++) out[i] = (uint8_t)(m >> (8 * i));
}

static void onRecv(const uint8_t *, const uint8_t *data, int len) {
  if ((len != (int)sizeof(Packet) && len != (int)kV1Len) || memcmp(data, "EOS1", 4) != 0) {
    foreign = foreign + 1;
    return;
  }
  Packet p = {};
  memcpy(&p, data, len);
  uint32_t grp = rxGroup;
  if (p.group != grp) return;
  if (grp) {
    // ve skupině jen podepsané pakety (ver 2) se správným podpisem
    if (p.ver != 2 || len != (int)sizeof(Packet)) return;
    uint8_t key[32], tag[8];
    portENTER_CRITICAL(&mux);
    memcpy(key, rxKey, 32);
    portEXIT_CRITICAL(&mux);
    signTag(key, data, kSignedLen, tag);
    uint8_t diff = 0;
    for (int i = 0; i < 8; i++) diff |= tag[i] ^ p.tag[i];
    if (diff) { foreign = foreign + 1; return; }
  } else if (p.ver != 1) return;
  const uint8_t *mac = p.src;
  p.dev[sizeof(p.dev) - 1] = p.id[sizeof(p.id) - 1] = p.name[sizeof(p.name) - 1] = p.unit[sizeof(p.unit) - 1] = 0;
  received = received + 1;
  uint32_t now = millis();
  portENTER_CRITICAL(&mux);
  int slot = -1, freeSlot = -1, oldest = 0;
  for (int i = 0; i < MAX_ENTRIES; i++) {
    if (table[i].used) {
      if (!memcmp(table[i].mac, mac, 6) && !strcmp(table[i].id, p.id)) { slot = i; break; }
      if (table[i].lastMs < table[oldest].lastMs) oldest = i;
    } else if (freeSlot < 0) freeSlot = i;
  }
  if (slot >= 0 && grp && table[slot].boot == p.boot && p.seq <= table[slot].seq) {  // opakovaný starý paket
    portEXIT_CRITICAL(&mux);
    return;
  }
  if (slot < 0) slot = freeSlot >= 0 ? freeSlot : oldest;
  Entry &e = table[slot];
  e.boot = p.boot;
  e.seq = p.seq;
  e.used = true;
  memcpy(e.mac, mac, 6);
  copyStr(e.dev, sizeof(e.dev), p.dev);
  copyStr(e.id, sizeof(e.id), p.id);
  copyStr(e.name, sizeof(e.name), p.name);
  copyStr(e.unit, sizeof(e.unit), p.unit);
  e.value = isfinite(p.value) ? p.value : 0.0f;
  e.valid = p.valid && isfinite(p.value);  // NaN od cizí desky = neplatné čidlo (termostat jinak zamrzne)
  e.onOff = p.isOnOff;
  e.lastMs = now;
  portEXIT_CRITICAL(&mux);
}

static bool parseRemote(const String &remote, uint8_t mac[6], String &id);
static void refreshKey();

// Autotest příjmu (sériový příkaz @CFG ESPNOWTEST): paket „z jiné desky“ projde stejnou cestou jako z rádia.
String espnowSelfTest() {
  Packet p = {};
  memcpy(p.magic, "EOS1", 4);
  p.ver = 1;
  p.valid = 1;
  const uint8_t fake[6] = {0x7C, 0xDF, 0xA1, 0x3B, 0x90, 0x14};
  memcpy(p.src, fake, 6);
  refreshKey();
  p.group = rxGroup;
  if (p.group) { p.ver = 2; p.boot = 77; p.seq = 1; signTag(rxKey, (const uint8_t *)&p, kSignedLen, p.tag); }
  const int plen = p.group ? (int)sizeof(p) : (int)kV1Len;
  p.value = 6.4f;
  copyStr(p.dev, sizeof(p.dev), "Sklenik");
  copyStr(p.id, sizeof(p.id), "tVenku");
  copyStr(p.name, sizeof(p.name), "Teplota venku");
  copyStr(p.unit, sizeof(p.unit), "C");
  onRecv(fake, (const uint8_t *)&p, plen);
  RemoteReading r;
  bool a = espnowGet("7C:DF:A1:3B:90:14/tVenku", r) && r.valid && fabsf(r.value - 6.4f) < 0.001f;
  p.value = 7.5f;
  if (p.group) { p.seq = 2; signTag(rxKey, (const uint8_t *)&p, kSignedLen, p.tag); }
  onRecv(fake, (const uint8_t *)&p, plen);
  bool b = espnowGet("7C:DF:A1:3B:90:14/tVenku", r) && fabsf(r.value - 7.5f) < 0.001f;  // přepíše, nepřidá
  Packet q = p;
  q.group ^= 0x55AA;
  copyStr(q.id, sizeof(q.id), "cizi");
  onRecv(fake, (const uint8_t *)&q, plen);
  bool c = !espnowGet("7C:DF:A1:3B:90:14/cizi", r);  // jiná skupina = ignorovat
  if (p.group) {  // podvržený podpis a opakovaný paket = ignorovat
    Packet f = p;
    f.value = 99.0f;
    f.seq = 3;
    onRecv(fake, (const uint8_t *)&f, plen);
    onRecv(fake, (const uint8_t *)&p, plen);  // seq 2 znovu
    c = c && espnowGet("7C:DF:A1:3B:90:14/tVenku", r) && fabsf(r.value - 7.5f) < 0.001f;
  }
  const uint8_t junk[10] = {1, 2, 3};
  onRecv(fake, junk, sizeof(junk));
  bool d = !espnowGet("7C:DF:A1:3B:90:14/x", r);
  // úklid testovacích záznamů
  portENTER_CRITICAL(&mux);
  for (auto &e : table) if (e.used && !memcmp(e.mac, fake, 6)) e.used = false;
  portEXIT_CRITICAL(&mux);
  int ok = a + b + c + d;
  return String(ok) + "/4 prijem:" + (a ? "ok" : "CHYBA") + " prepis:" + (b ? "ok" : "CHYBA") + " skupina:" + (c ? "ok" : "CHYBA") + " cizi:" + (d ? "ok" : "CHYBA");
}

// ESP-IDF 5 (jádro 3.x) předává místo MAC odesílatele strukturu esp_now_recv_info_t.
#if ESP_ARDUINO_VERSION_MAJOR >= 3
static void onRecvCb(const esp_now_recv_info_t *, const uint8_t *data, int len) { onRecv(nullptr, data, len); }
#else
static void onRecvCb(const uint8_t *mac, const uint8_t *data, int len) { onRecv(mac, data, len); }
#endif

static bool needReceive() {
  if (untilPending(discoverUntil, millis())) return true;
  for (auto &b : gCfg.blocks)
    if (b.kind == Kind::Sensor && b.source == "espnow") return true;
  return false;
}

static bool ensureStarted() {
  if (WiFi.getMode() == WIFI_OFF) return false;
  if (!started) {
    if (esp_now_init() != ESP_OK) {
      Serial.println("[espnow] init selhal");
      return false;
    }
    esp_now_register_recv_cb(onRecvCb);
    started = true;
    Serial.println("[espnow] zapnuto");
  }
  // Vysílá se přes STA, když deska je v domácí síti; jinak přes vlastní AP (kanál 6).
  wifi_interface_t want = (WiFi.getMode() & WIFI_MODE_STA) ? WIFI_IF_STA : WIFI_IF_AP;
  if (!peerAdded || want != peerIf) {
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, BCAST, 6);
    peer.channel = 0;  // aktuální kanál rozhraní
    peer.ifidx = want;
    peer.encrypt = false;
    esp_err_t r = peerAdded ? esp_now_mod_peer(&peer) : esp_now_add_peer(&peer);
    if (r == ESP_OK) {
      peerAdded = true;
      peerIf = want;
    }
  }
  return peerAdded;
}

static void sendAll() {
  // aktuální hodnoty ber z enginu (stejné, jaké ukazuje aplikace)
  JsonDocument doc;
  JsonObject blocks = doc.to<JsonObject>();
  engineWriteState(blocks);
  uint32_t g = groupHash(gCfg.espnowGroup);
  String dev = gCfg.espnowName.length() ? gCfg.espnowName : WiFi.softAPSSID();
  for (auto &b : gCfg.blocks) {
    JsonObject o = blocks[b.id.c_str()];
    if (o.isNull()) continue;
    Packet p = {};
    memcpy(p.magic, "EOS1", 4);
    p.ver = 1;
    baseMac(p.src);
    p.group = g;
    bool hasTemp = !o["temp"].isNull() || !o["valid"].isNull();
    bool isSensorish = b.kind == Kind::Sensor || b.kind == Kind::Temperature || b.kind == Kind::AnalogChannel;
    if (isSensorish && hasTemp) {
      p.valid = (o["valid"] | false) && !o["temp"].isNull();
      p.value = o["temp"] | 0.0f;
      copyStr(p.unit, sizeof(p.unit), sensorUnit(b));
    } else if (!o["output"].isNull() && (b.kind == Kind::BinarySensor || b.kind == Kind::DigitalOut || b.kind == Kind::Thermostat)) {
      p.valid = true;
      p.isOnOff = 1;
      p.value = (o["output"] | false) ? 1.0f : 0.0f;
    } else {
      continue;
    }
    copyStr(p.dev, sizeof(p.dev), dev.c_str());
    copyStr(p.id, sizeof(p.id), b.id.c_str());
    copyStr(p.name, sizeof(p.name), b.name.c_str());
    size_t plen = kV1Len;
    if (g) {
      p.ver = 2;
      p.boot = myBoot;
      p.seq = ++mySeq;
      signTag(txKey, (const uint8_t *)&p, kSignedLen, p.tag);
      plen = sizeof(p);
    }
    if (esp_now_send(BCAST, (const uint8_t *)&p, plen) == ESP_OK) sent++;
    else sendFail++;
    delay(2);
  }
}

static void refreshKey() {
  uint32_t g = groupHash(gCfg.espnowGroup);
  if (!myBoot) myBoot = esp_random() | 1;
  if (g != keyFor) {
    uint8_t k[32];
    deriveKey(gCfg.espnowGroup, k);
    memcpy(txKey, k, 32);
    portENTER_CRITICAL(&mux);
    memcpy(rxKey, k, 32);
    portEXIT_CRITICAL(&mux);
    keyFor = g;
  }
  rxGroup = g;
}

void espnowLoop() {
  refreshKey();
  uint32_t now = millis();
  if (now - lastCheck < 500) return;
  lastCheck = now;
  bool rx = needReceive();
  if (!gCfg.espnowShare && !rx && !started) return;
  if (!ensureStarted()) return;
  if (gCfg.espnowShare && now - lastSend >= 5000) {
    lastSend = now;
    sendAll();
  }
}

static bool parseRemote(const String &remote, uint8_t mac[6], String &id) {
  int slash = remote.indexOf('/');
  if (slash != 17) return false;
  unsigned v[6];
  if (sscanf(remote.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; i++) mac[i] = (uint8_t)v[i];
  id = remote.substring(slash + 1);
  return id.length() > 0;
}

bool espnowGet(const String &remote, RemoteReading &out) {
  uint8_t mac[6];
  String id;
  if (!parseRemote(remote, mac, id)) return false;
  bool found = false;
  portENTER_CRITICAL(&mux);
  for (int i = 0; i < MAX_ENTRIES; i++) {
    Entry &e = table[i];
    if (e.used && !memcmp(e.mac, mac, 6) && !strcmp(e.id, id.c_str())) {
      out.value = e.value;
      out.valid = e.valid;
      out.ageS = (millis() - e.lastMs) / 1000;
      found = true;
      break;
    }
  }
  portEXIT_CRITICAL(&mux);
  return found;
}

String espnowJson() {
  discoverUntil = (millis() + 120000) | 1;
  ensureStarted();
  JsonDocument doc;
  doc["ok"] = true;
  doc["running"] = started;
  doc["share"] = gCfg.espnowShare;
  uint8_t mac[6];
  baseMac(mac);
  char ms[18];
  macStr(mac, ms);
  doc["mac"] = ms;
  uint8_t ch = 0;
  wifi_second_chan_t sc;
  esp_wifi_get_channel(&ch, &sc);
  doc["channel"] = ch;
  doc["sent"] = sent;
  doc["sendFail"] = sendFail;
  doc["received"] = (uint32_t)received;
  doc["foreign"] = (uint32_t)foreign;
  doc["heap"] = ESP.getFreeHeap();
  doc["heapMaxBlock"] = ESP.getMaxAllocHeap();
  JsonArray arr = doc["items"].to<JsonArray>();
  static Entry (&copy)[MAX_ENTRIES] = *new Entry[1][MAX_ENTRIES]();  // ~3 kB — ne na zásobníku vlákna webu ani ve statické RAM (S2)
  portENTER_CRITICAL(&mux);
  memcpy(copy, table, sizeof(table));
  portEXIT_CRITICAL(&mux);
  uint32_t now = millis();
  for (auto &e : copy) {
    if (!e.used) continue;
    JsonObject o = arr.add<JsonObject>();
    macStr(e.mac, ms);
    o["remote"] = String(ms) + "/" + e.id;
    o["dev"] = e.dev;
    o["name"] = e.name;
    o["unit"] = e.unit;
    o["onoff"] = e.onOff;
    if (e.valid) o["value"] = roundf(e.value * 100.0f) / 100.0f;
    o["age"] = (now - e.lastMs) / 1000;
  }
  String out;
  serializeJson(doc, out);
  return out;
}
