#include "ble_sensors.h"

#include <ArduinoJson.h>

#include "config.h"

#if __has_include(<NimBLEDevice.h>)
#include <NimBLEDevice.h>
#include <WiFi.h>
#define ESP_OS_BLE_SCAN 1
#else
#define ESP_OS_BLE_SCAN 0
#endif

#if ESP_OS_BLE_SCAN

static const int kMaxDev = 24;
static const uint32_t kDiscoverMs = 120000;  // jak dlouho se hledá po otevření hledání v aplikaci

struct Dev {
  uint8_t mac[6];  // v pořadí, jak se adresa píše (A4:C1:38…)
  char name[21];
  const char *fmt;
  int8_t rssi;
  uint32_t lastMs;
  float temp, hum, batt;
  bool hasTemp, hasHum, hasBatt;
  bool used;
};

static Dev devs[kMaxDev];
static portMUX_TYPE devLock = portMUX_INITIALIZER_UNLOCKED;
static bool inited = false;
static bool scanning = false;
static uint32_t discoverUntil = 0;
static uint32_t lastCheck = 0;
static volatile uint32_t heard = 0;  // všechna zachycená vysílání (i neznámá) — pro kontrolu, že rádio poslouchá

// ---------- dekódování jednotlivých formátů ----------
struct Decoded {
  float temp = 0, hum = 0, batt = 0;
  bool hasTemp = false, hasHum = false, hasBatt = false;
  const char *fmt = nullptr;
};

static int16_t s16le(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static uint16_t u16le(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t s16be(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }

// pvvx (15 B) a ATC1441 (13 B), služba 0x181A
static bool decode181A(const uint8_t *d, int n, Decoded &o) {
  if (n == 15) {
    o.temp = s16le(d + 6) / 100.0f;
    o.hum = u16le(d + 8) / 100.0f;
    o.batt = d[12];
    o.fmt = "pvvx";
  } else if (n == 13) {
    o.temp = s16be(d + 6) / 10.0f;
    o.hum = d[8];
    o.batt = d[9];
    o.fmt = "ATC";
  } else {
    return false;
  }
  o.hasTemp = o.hasHum = o.hasBatt = true;
  return true;
}

// délka dat objektu BTHome v2 podle jeho čísla; −1 = neznámý (dál se číst nedá)
static int bthomeLen(uint8_t id) {
  if (id >= 0x15 && id <= 0x2D) return 1;  // ano/ne stavy
  switch (id) {
    case 0x00: case 0x01: case 0x09: case 0x0F: case 0x10: case 0x11: case 0x2E: case 0x2F:
    case 0x3A: case 0x46: case 0x57: case 0x58: case 0x59: case 0x60: return 1;
    case 0x02: case 0x03: case 0x06: case 0x07: case 0x08: case 0x0C: case 0x0D: case 0x0E:
    case 0x12: case 0x13: case 0x14: case 0x3C: case 0x3D: case 0x3F: case 0x40: case 0x41:
    case 0x43: case 0x44: case 0x45: case 0x47: case 0x48: case 0x49: case 0x4A: case 0x51:
    case 0x52: case 0x56: case 0x5A: case 0x5D: case 0x5E: case 0x5F: case 0xF0: return 2;
    case 0x04: case 0x05: case 0x0A: case 0x0B: case 0x42: case 0x4B: case 0xF2: return 3;
    case 0x3E: case 0x4C: case 0x4D: case 0x4E: case 0x4F: case 0x50: case 0x55: case 0x5B:
    case 0x5C: case 0xF1: return 4;
    default: return -1;
  }
}

static bool decodeBthome(const uint8_t *d, int n, Decoded &o) {
  if (n < 2) return false;
  if (d[0] & 0x01) return false;           // šifrované — bez klíče nečitelné
  if ((d[0] >> 5) != 2) return false;      // jen verze 2
  int i = 1;
  while (i < n) {
    uint8_t id = d[i++];
    int len;
    if (id == 0x53 || id == 0x54) {        // text / surová data s vlastní délkou
      if (i >= n) break;
      len = 1 + d[i];
    } else {
      len = bthomeLen(id);
    }
    if (len < 0 || i + len > n) break;
    const uint8_t *v = d + i;
    if (id == 0x01) { o.batt = v[0]; o.hasBatt = true; }
    else if (id == 0x02) { o.temp = s16le(v) / 100.0f; o.hasTemp = true; }
    else if (id == 0x45) { o.temp = s16le(v) / 10.0f; o.hasTemp = true; }
    else if (id == 0x57) { o.temp = (int8_t)v[0]; o.hasTemp = true; }
    else if (id == 0x03) { o.hum = u16le(v) / 100.0f; o.hasHum = true; }
    else if (id == 0x2E) { o.hum = v[0]; o.hasHum = true; }
    i += len;
  }
  if (!o.hasTemp && !o.hasHum) return false;
  o.fmt = "BTHome";
  return true;
}

// Xiaomi MiBeacon (nešifrovaný), služba 0xFE95
static bool decodeMiBeacon(const uint8_t *d, int n, Decoded &o) {
  if (n < 5) return false;
  uint16_t fc = u16le(d);
  if (fc & 0x0008) return false;  // šifrované (např. LYWSD03MMC s původním firmwarem)
  if (!(fc & 0x0040)) return false;  // nic neměří
  int i = 5;
  if (fc & 0x0010) i += 6;  // MAC
  if (fc & 0x0020) {        // schopnosti
    if (i >= n) return false;
    uint8_t cap = d[i++];
    if (cap & 0x20) i += 2;
  }
  while (i + 3 <= n) {
    uint16_t id = u16le(d + i);
    int len = d[i + 2];
    const uint8_t *v = d + i + 3;
    if (i + 3 + len > n) break;
    if (id == 0x1004 && len >= 2) { o.temp = s16le(v) / 10.0f; o.hasTemp = true; }
    else if (id == 0x1006 && len >= 2) { o.hum = u16le(v) / 10.0f; o.hasHum = true; }
    else if (id == 0x100A && len >= 1) { o.batt = v[0]; o.hasBatt = true; }
    else if (id == 0x100D && len >= 4) { o.temp = s16le(v) / 10.0f; o.hum = u16le(v + 2) / 10.0f; o.hasTemp = o.hasHum = true; }
    i += 3 + len;
  }
  if (!o.hasTemp && !o.hasHum && !o.hasBatt) return false;
  o.fmt = "Xiaomi";
  return true;
}

// Govee, data výrobce 0xEC88 (d začíná za číslem výrobce)
static bool decodeGovee(const uint8_t *d, int n, Decoded &o) {
  if (n == 7 && d[0] == 0x00) {  // H5074: teplota a vlhkost ×100
    o.temp = s16le(d + 1) / 100.0f;
    o.hum = u16le(d + 3) / 100.0f;
    o.batt = d[5];
  } else if ((n == 6 || n == 5) && d[0] == 0x00) {  // H5072/H5075/H5101…: 3 bajty dohromady
    uint32_t v = ((uint32_t)d[1] << 16) | ((uint32_t)d[2] << 8) | d[3];
    bool neg = v & 0x800000;
    v &= 0x7FFFFF;
    o.temp = (v / 1000) / 10.0f;
    if (neg) o.temp = -o.temp;
    o.hum = (v % 1000) / 10.0f;
    o.batt = d[4] & 0x7F;
  } else {
    return false;
  }
  if (o.hum < 0 || o.hum > 100 || o.temp < -40 || o.temp > 100) return false;
  o.hasTemp = o.hasHum = o.hasBatt = true;
  o.fmt = "Govee";
  return true;
}

// Projde reklamní pakety (AD struktury) a vytáhne, co zná.
static bool decodePayload(const uint8_t *p, int n, Decoded &o, char *name, int nameMax) {
  bool ok = false;
  int i = 0;
  while (i + 1 < n) {
    int len = p[i];
    if (len == 0 || i + 1 + len > n) break;
    uint8_t type = p[i + 1];
    const uint8_t *d = p + i + 2;
    int dl = len - 1;
    if (type == 0x16 && dl >= 2) {  // data služby, 16bitové UUID
      uint16_t uuid = u16le(d);
      if (uuid == 0x181A) ok = decode181A(d + 2, dl - 2, o) || ok;
      else if (uuid == 0xFCD2) ok = decodeBthome(d + 2, dl - 2, o) || ok;
      else if (uuid == 0xFE95) ok = decodeMiBeacon(d + 2, dl - 2, o) || ok;
    } else if (type == 0xFF && dl >= 2 && u16le(d) == 0xEC88) {
      ok = decodeGovee(d + 2, dl - 2, o) || ok;
    } else if ((type == 0x09 || type == 0x08) && name && name[0] == 0) {
      int m = dl < nameMax - 1 ? dl : nameMax - 1;
      for (int k = 0; k < m; k++) name[k] = (d[k] >= 32 && d[k] < 127) ? (char)d[k] : '?';
      name[m] = 0;
    }
    i += 1 + len;
  }
  return ok;
}

// Autotest dekodérů na vzorových paketech (sériový příkaz @CFG BLETEST) — ověří formáty i bez teploměru.
String bleSelfTest() {
  struct Case { const char *name; uint8_t len; uint8_t p[31]; float t, h, b; };
  static const Case cases[] = {
    {"BTHome", 16, {0x02, 0x01, 0x06, 0x0C, 0x16, 0xD2, 0xFC, 0x40, 0x02, 0x29, 0x09, 0x03, 0x88, 0x15, 0x01, 0x55}, 23.45f, 55.12f, 85},
    {"pvvx", 19, {0x12, 0x16, 0x1A, 0x18, 0x01, 0x00, 0x00, 0x38, 0xC1, 0xA4, 0x29, 0x09, 0x88, 0x15, 0xB8, 0x0B, 0x50, 0x07, 0x05}, 23.45f, 55.12f, 80},
    {"ATC", 17, {0x10, 0x16, 0x1A, 0x18, 0xA4, 0xC1, 0x38, 0x00, 0x00, 0x01, 0x00, 0xEA, 0x37, 0x50, 0x0B, 0xB8, 0x07}, 23.4f, 55, 80},
    {"Xiaomi", 22, {0x15, 0x16, 0x95, 0xFE, 0x50, 0x50, 0xAA, 0x01, 0x01, 0x01, 0x00, 0x00, 0x38, 0xC1, 0xA4, 0x0D, 0x10, 0x04, 0xEA, 0x00, 0x26, 0x02}, 23.4f, 55, -1},
    {"Govee", 10, {0x09, 0xFF, 0x88, 0xEC, 0x00, 0x03, 0x9B, 0x2C, 0x55, 0x00}, 23.6f, 33.2f, 85},
  };
  String out;
  int ok = 0, n = 0;
  for (auto &c : cases) {
    Decoded o;
    char name[21] = {0};
    bool got = decodePayload(c.p, c.len, o, name, sizeof(name));
    bool pass = got && o.fmt && !strcmp(o.fmt, c.name) && o.hasTemp && fabsf(o.temp - c.t) < 0.01f && o.hasHum && fabsf(o.hum - c.h) < 0.01f &&
                (c.b < 0 || (o.hasBatt && fabsf(o.batt - c.b) < 0.01f));
    n++;
    if (pass) ok++;
    out += String(" ") + c.name + (pass ? ":ok" : ":CHYBA(" + String(o.temp, 2) + "/" + String(o.hum, 2) + "/" + String(o.batt, 0) + ")");
  }
  // šifrovaný BTHome se nesmí přečíst
  static const uint8_t enc[] = {0x0C, 0x16, 0xD2, 0xFC, 0x41, 0x02, 0x29, 0x09, 0x03, 0x88, 0x15, 0x01, 0x55};
  Decoded o;
  bool encPass = !decodePayload(enc, sizeof(enc), o, nullptr, 0);
  n++;
  if (encPass) ok++;
  out += encPass ? " sifrovany:ok" : " sifrovany:CHYBA";
  return String(ok) + "/" + String(n) + out;
}

class ScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *adv) override {
    heard = heard + 1;
    Decoded o;
    char name[21] = {0};
    if (!decodePayload(adv->getPayload().data(), (int)adv->getPayload().size(), o, name, sizeof(name))) return;
    const uint8_t *raw = adv->getAddress().getVal();  // od nejnižšího bajtu
    uint8_t mac[6];
    for (int k = 0; k < 6; k++) mac[k] = raw[5 - k];
    uint32_t now = millis();
    portENTER_CRITICAL(&devLock);
    int slot = -1, oldest = 0;
    for (int k = 0; k < kMaxDev; k++) {
      if (devs[k].used && !memcmp(devs[k].mac, mac, 6)) { slot = k; break; }
      if (!devs[k].used && slot < 0) slot = k;
    }
    if (slot < 0 || (devs[slot].used && memcmp(devs[slot].mac, mac, 6))) {
      // plno: přepiš nejdéle neslyšené
      for (int k = 1; k < kMaxDev; k++) if ((int32_t)(devs[k].lastMs - devs[oldest].lastMs) < 0) oldest = k;
      slot = oldest;
    }
    Dev &d = devs[slot];
    if (!d.used || memcmp(d.mac, mac, 6)) {
      memset(&d, 0, sizeof(d));
      memcpy(d.mac, mac, 6);
      d.used = true;
    }
    if (name[0]) memcpy(d.name, name, sizeof(d.name));
    d.fmt = o.fmt;
    d.rssi = (int8_t)adv->getRSSI();
    d.lastMs = now;
    if (o.hasTemp) { d.temp = o.temp; d.hasTemp = true; }
    if (o.hasHum) { d.hum = o.hum; d.hasHum = true; }
    if (o.hasBatt) { d.batt = o.batt; d.hasBatt = true; }
    portEXIT_CRITICAL(&devLock);
  }
};

static ScanCallbacks scanCb;

static bool parseMac(const String &s, uint8_t *out) {
  if (s.length() != 17) return false;
  for (int k = 0; k < 6; k++) {
    char hex[3] = {s[k * 3], s[k * 3 + 1], 0};
    char *end = nullptr;
    long v = strtol(hex, &end, 16);
    if (end != hex + 2) return false;
    out[k] = (uint8_t)v;
  }
  return true;
}

static bool configWantsBle() {
  for (auto &b : gCfg.blocks) if (b.kind == Kind::Sensor && b.source == "ble") return true;
  return false;
}

static void startScan() {
  if (!inited) {
    // Wi‑Fi a Bluetooth sdílejí jedno rádio. Bez úsporného režimu Wi‑Fi (setSleep(false) v net.cpp)
    // zapnutí Bluetooth v ESP-IDF skončí abort() v coex_core_enable — proto nejdřív úsporný režim.
    WiFi.setSleep(true);
    if (!NimBLEDevice::isInitialized()) NimBLEDevice::init("");
    inited = true;
  }
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCb, true);         // chceme každé vysílání, ne jen první
  scan->setActiveScan(false);                          // jen poslouchat
  scan->setInterval(320);                              // v ms; okno 30 ms nechá dost času Wi‑Fi
  scan->setWindow(30);
  scan->setDuplicateFilter(false);
  scan->setMaxResults(0);                              // neukládat seznam, stačí callback
  scanning = scan->start(0, false, true);     // 0 = bez konce
  Serial.println(scanning ? "BLE sken bezi" : "BLE sken nejde spustit");
}

static void stopScan() {
  if (inited) NimBLEDevice::getScan()->stop();
  scanning = false;
  Serial.println("BLE sken zastaven");
}

void bleSensorsRelease() {
#if !defined(ESP_OS_BLE_PROV) || !ESP_OS_BLE_PROV
  if (!inited) return;
  NimBLEDevice::getScan()->stop();
  NimBLEDevice::deinit(true);
  WiFi.setSleep(false);  // Bluetooth je pryč — zpět na Wi‑Fi bez úspor (rychlejší odezva webu)
  inited = false;
  scanning = false;
  lastCheck = millis();  // znovu nejdřív za sekundu
  Serial.printf("BLE uvolneno, volna RAM %u\n", (unsigned)ESP.getFreeHeap());
#endif
}

bool bleSensorsAvailable() { return true; }

void bleSensorsLoop() {
  uint32_t now = millis();
  if (now - lastCheck < 1000) return;
  lastCheck = now;
  bool want = configWantsBle() || untilPending(discoverUntil, now);
  if (want && !scanning) startScan();
  else if (!want && scanning) stopScan();
  else if (want && scanning && !NimBLEDevice::getScan()->isScanning()) startScan();  // sken se sám zastavil
}

bool bleSensorsGet(const String &addr, BleReading &out) {
  uint8_t mac[6];
  if (!parseMac(addr, mac)) return false;
  bool found = false;
  uint32_t now = millis();
  portENTER_CRITICAL(&devLock);
  for (auto &d : devs) {
    if (!d.used || memcmp(d.mac, mac, 6)) continue;
    out.temp = d.temp; out.hum = d.hum; out.batt = d.batt;
    out.hasTemp = d.hasTemp; out.hasHum = d.hasHum; out.hasBatt = d.hasBatt;
    out.rssi = d.rssi;
    out.ageS = (now - d.lastMs) / 1000;
    found = true;
    break;
  }
  portEXIT_CRITICAL(&devLock);
  return found;
}

String bleSensorsJson() {
  discoverUntil = (millis() + kDiscoverMs) | 1;
  bleSensorsLoop();
  static Dev (&copy)[kMaxDev] = *new Dev[1][kMaxDev]();  // ~1,3 kB na haldě, ne na zásobníku webu
  portENTER_CRITICAL(&devLock);
  memcpy(copy, devs, sizeof(devs));
  portEXIT_CRITICAL(&devLock);
  uint32_t now = millis();
  JsonDocument doc;
  doc["ok"] = true;
  doc["available"] = true;
  doc["scanning"] = scanning;
  doc["heard"] = (uint32_t)heard;
  JsonArray arr = doc["devices"].to<JsonArray>();
  for (auto &d : copy) {
    if (!d.used) continue;
    JsonObject o = arr.add<JsonObject>();
    char addr[18];
    snprintf(addr, sizeof(addr), "%02X:%02X:%02X:%02X:%02X:%02X", d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
    o["addr"] = addr;
    o["name"] = d.name;
    o["fmt"] = d.fmt ? d.fmt : "";
    o["rssi"] = d.rssi;
    o["age"] = (now - d.lastMs) / 1000;
    if (d.hasTemp) o["temp"] = roundf(d.temp * 10) / 10;
    if (d.hasHum) o["hum"] = roundf(d.hum * 10) / 10;
    if (d.hasBatt) o["batt"] = (int)d.batt;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

#else  // ESP32-S2 nebo sestavení bez NimBLE

String bleSelfTest() { return "bez Bluetooth"; }
bool bleSensorsAvailable() { return false; }
void bleSensorsRelease() {}
void bleSensorsLoop() {}
bool bleSensorsGet(const String &, BleReading &) { return false; }
String bleSensorsJson() { return "{\"ok\":true,\"available\":false,\"scanning\":false,\"devices\":[]}"; }

#endif
