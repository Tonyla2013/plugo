#include "serial_cfg.h"

#include <Arduino.h>

#include "app.h"
#include <ArduinoJson.h>

#include "board.h"
#include "config.h"
#include "ble_sensors.h"
#include "espnow_link.h"
#include "sensors.h"

static const size_t CFG_LINE_MAX = 320;
static const size_t CFG_MAX = 65536;  // stejný strop jako POST /api/config

// Na deskách s USB přímo v čipu (S2, S3, C3 s ARDUINO_USB_CDC_ON_BOOT) je Serial nativní USB,
// ale převodník na desce (CP210x, CH340, CH343 — např. S3 DevKitC „UART“ port) vede na UART0.
// Posloucháme proto na obou a odpovídáme tam, odkud přišel příkaz.
struct Chan {
  Stream *s;
  String line;
  bool overflow;
};
#if ARDUINO_USB_CDC_ON_BOOT && !CONFIG_IDF_TARGET_ESP32C3  // C3: UART0 = GPIO 20/21, volné piny pro návrh
static Chan chans[] = {{&Serial, "", false}, {&Serial0, "", false}};
#else
static Chan chans[] = {{&Serial, "", false}};
#endif
static Stream *out = &Serial;

static bool receiving = false;
static size_t expected = 0;
static String body;

static uint32_t crc32Of(const String &s) {
  uint32_t crc = 0xFFFFFFFFu;
  const uint8_t *p = (const uint8_t *)s.c_str();
  for (size_t i = 0; i < s.length(); i++) {
    crc ^= p[i];
    for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

static void reply(const String &msg) {
  out->print("@ESPOS ");
  out->println(msg);
  out->flush();
}

static void resetTransfer() {
  receiving = false;
  expected = 0;
  body = String();
}

static void finish(const String &crcHex) {
  if (!receiving) { reply("ERR neni zahajeno"); return; }
  if (body.length() != expected) {
    reply("ERR delka " + String((unsigned)body.length()) + "/" + String((unsigned)expected));
    resetTransfer();
    return;
  }
  uint32_t want = strtoul(crcHex.c_str(), nullptr, 16);
  if (crc32Of(body) != want) {
    reply("ERR crc");
    resetTransfer();
    return;
  }
  bleSensorsRelease();  // Bluetooth zabírá ~50 kB RAM, velký návrh by se jinak nemusel vejít
  AppConfig next;
  String err;
  if (!parseConfig(body, next, err)) {
    err.replace("\n", " ");
    reply("ERR " + err);
    resetTransfer();
    return;
  }
  // bakeId musí zůstat jako ve firmwaru, jinak by ho deska po restartu přepsala zapečeným návrhem.
  next.bakeId = gCfg.bakeId;
  gCfg = next;
  resetTransfer();
  saveNow();
  reply("DONE " + String((unsigned)gCfg.blocks.size()));
  out->println("Nastaveni z USB ulozeno, restart");
  out->flush();
  delay(300);
  ESP.restart();
}

static void handleLine(const String &l) {
  if (!l.startsWith("@CFG ")) return;
  String rest = l.substring(5);
  if (rest == "HELLO") {
    reply(String("HELLO ") + ESP_OS_VERSION + " " + boardId() + " " + (gCfg.bakeId.length() ? gCfg.bakeId : "-") + " " + String((unsigned)gCfg.blocks.size()) + (boardHasOtaSlot() ? " ota" : " noota"));
  } else if (rest.startsWith("BEGIN ")) {
    size_t n = (size_t)rest.substring(6).toInt();
    if (n == 0 || n > CFG_MAX) { reply("ERR velikost"); return; }
    resetTransfer();
    if (!body.reserve(n + 1)) { reply("ERR malo pameti"); return; }
    receiving = true;
    expected = n;
    reply("READY");
  } else if (rest.startsWith("D ")) {
    if (!receiving) { reply("ERR neni zahajeno"); return; }
    body += rest.substring(2);
    if (body.length() > expected) {
      reply("ERR prilis dat");
      resetTransfer();
      return;
    }
    reply("ACK " + String((unsigned)body.length()));
  } else if (rest.startsWith("END ")) {
    finish(rest.substring(4));
  } else if (rest == "BLETEST") {
    reply("BLETEST " + bleSelfTest());
  } else if (rest == "CAP") {
    JsonDocument d;
    boardCapacity(d.to<JsonObject>());
    String j;
    serializeJson(d, j);
    reply("CAP " + j);
  } else if (rest == "ESPNOWTEST") {
    reply("ESPNOWTEST " + espnowSelfTest());
  } else if (rest == "ESPNOW") {
    reply("ESPNOW " + espnowJson());
  } else if (rest == "BLE") {
    reply("BLE " + bleSensorsJson());
  } else if (rest == "GET") {
    // Diagnostika: návrh v desce, heslo Wi‑Fi se nikdy neposílá.
    JsonDocument d;
    if (deserializeJson(d, configToJson(gCfg))) { reply("ERR json"); return; }
    if (!d["wifi"]["password"].isNull()) d["wifi"]["password"] = String(gCfg.pass.length() ? "***" : "");
    String j;
    serializeJson(d, j);
    reply("CFG " + j);
  } else if (rest == "I2C") {
    uint8_t found[24];
    int sda = -1, scl = -1;
    int n = sensorsI2cScan(-1, -1, found, 24, sda, scl);
    String j = "{\"sda\":" + String(sda) + ",\"scl\":" + String(scl) + ",\"found\":[";
    for (int i = 0; i < n; i++) { if (i) j += ","; j += String(found[i]); }
    j += "]}";
    reply("I2C " + (n < 0 ? String("{\"error\":\"sbernice neni nastavena\"}") : j));
  } else if (rest.startsWith("I2C ")) {
    int sp = rest.indexOf(' ', 4);
    int sdaIn = rest.substring(4, sp).toInt();
    int sclIn = sp > 0 ? rest.substring(sp + 1).toInt() : -1;
    uint8_t found[24];
    int lvS = -1, lvC = -1;
    int n = sensorsI2cProbe(sdaIn, sclIn, found, 24, lvS, lvC);
    if (n < 0) { reply("I2C {\"error\":\"spatne piny\"}"); return; }
    String j = "{\"sda\":" + String(sdaIn) + ",\"scl\":" + String(sclIn) + ",\"idleSda\":" + String(lvS) + ",\"idleScl\":" + String(lvC) + ",\"found\":[";
    for (int i = 0; i < n; i++) { if (i) j += ","; j += String(found[i]); }
    j += "]}";
    reply("I2C " + j);
  } else if (rest == "ABORT") {
    resetTransfer();
    reply("ABORTED");
  }
}

void serialCfgBegin() {
#if ARDUINO_USB_CDC_ON_BOOT && !CONFIG_IDF_TARGET_ESP32C3  // C3: UART0 = GPIO 20/21, volné piny pro návrh
  Serial0.begin(115200);
#endif
}

void serialCfgLoop() {
  // Bez časového limitu: čte jen to, co už leží v bufferu, loop() tím nezdržuje.
  for (auto &ch : chans) {
    int budget = 512;
    while (budget-- > 0 && ch.s->available() > 0) {
      int c = ch.s->read();
      if (c < 0) break;
      if (c == '\r') continue;
      if (c == '\n') {
        if (!ch.overflow) {
          out = ch.s;
          handleLine(ch.line);
        }
        ch.line = "";
        ch.overflow = false;
        continue;
      }
      if (ch.line.length() >= CFG_LINE_MAX) { ch.overflow = true; continue; }
      ch.line += (char)c;
    }
  }
}
