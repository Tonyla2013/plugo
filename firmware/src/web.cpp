#include "web.h"

#include <DNSServer.h>
#include <functional>
#include <esp_random.h>
#include <mbedtls/sha256.h>
#include "ble_sensors.h"
#include "espnow_link.h"
#include <LittleFS.h>
#include <Update.h>
#include <WebServer.h>
#include <lwip/sockets.h>

#include "board.h"
#include "datalog.h"
#include <WiFi.h>

#include "app.h"
#include "config.h"
#include "doser.h"
#include "engine.h"
#include "mqtt.h"
#include "net.h"
#include "web_page.h"
#include "portal_page.h"
#include "lang.h"
#include "journal.h"
#include "sensors.h"
#include "notify.h"
#include "ws.h"
#include "motion.h"

/** WebServer, který požadavek začne číst, až když dorazila celá hlavička. Původní čte hned po prvním
 *  bajtu a klient posílající po bajtu (nebo zaseklý telefon) ho držel donekonečna — další stránky
 *  pak nešly otevřít. Kdo hlavičku nedopošle do 2 s, je odpojen. */
class PlugoServer : public WebServer {
 public:
  using WebServer::WebServer;
  bool hasUpload() const { return (bool)_currentUpload; }  // POST bez formuláře volá obsluhu jako „raw“ — upload() je pak prázdné
  void handleClient() override {
    if (_currentStatus == HC_NONE) {
      NetworkClient c = _server.accept();
      if (!c) {
        delay(1);
        return;
      }
      _currentClient = c;
      _currentStatus = HC_WAIT_READ;
      _statusChange = millis();
      return;  // číst až v dalším průchodu, po kontrole hlavičky
    }
    if (_currentStatus == HC_WAIT_READ && _currentClient.connected()) {
      static char buf[1024];
      int n = recv(_currentClient.fd(), buf, sizeof(buf), MSG_PEEK | MSG_DONTWAIT);
      bool ready = n >= (int)sizeof(buf) || (n > 0 && memmem(buf, n, "\r\n\r\n", 4));
      if (!ready) {
        if (n == 0 || millis() - _statusChange > 2000) {  // zavřel, nebo hlavičku nedoposlal
          _currentClient.stop();
          _currentClient = NetworkClient();
          _currentStatus = HC_NONE;
        } else {
          delay(1);
        }
        return;
      }
    }
    WebServer::handleClient();
  }
};
static PlugoServer server(80);
static DNSServer dnsServer;
static bool scanning = false;

static SemaphoreHandle_t gLock = nullptr;
static bool lockedByWeb = false;
void stateLock() { if (gLock) xSemaphoreTakeRecursive(gLock, portMAX_DELAY); }
void stateUnlock() { if (gLock) xSemaphoreGiveRecursive(gLock); }

static void sendJson(int code, const String &body) {
  // Bez Access-Control-Allow-Origin: stránka běží přímo z desky, cizí weby odpovědi číst nesmí.
  server.sendHeader("Cache-Control", "no-store");
  // Posílání pomalému klientovi může trvat vteřiny — automatika mezitím běží dál (zámek se pustí).
  if (lockedByWeb) stateUnlock();
  server.send(code, "application/json; charset=utf-8", body);
  if (lockedByWeb) stateLock();
}

static void sendOptions() {
  // Dotaz cizího webu „smím?“ — odpověď bez povolení, prohlížeč požadavek nepošle.
  server.send(204);
}

/* ---------- Ochrana před cizími weby (v3.3) ----------
   Host: jen adresa desky (IP, plugo.local, jméno v domácí síti) — jinak by šel trik
   „DNS rebinding“, kdy cizí doména ukazuje na desku. Origin: změny (POST) jen ze stránky
   desky; prohlížeč ho u cizího webu pošle vždy, nástroje bez prohlížeče (host, curl) ho neposílají. */
static String hostOnly(String h) {
  h.toLowerCase();
  if (h.startsWith("[")) return h;  // IPv6 v závorkách
  int c = h.indexOf(':');
  return c >= 0 ? h.substring(0, c) : h;
}
bool webHostAllowed(const String &hostHeader);
static bool hostAllowed(const String &hostHeader) { return webHostAllowed(hostHeader); }
bool webHostAllowed(const String &hostHeader) {
  String h = hostOnly(hostHeader);
  if (h.length() == 0) return true;  // HTTP/1.0 bez Host
  if (h.startsWith("[")) {
    // IPv6: jen tento počítač, lokální linka (fe80::) a soukromé (fc00::/7) — veřejná adresa = cizí web
    String a = h.substring(1);
    return a.startsWith("::1]") || a.startsWith("fe8") || a.startsWith("fe9") || a.startsWith("fea") || a.startsWith("feb") ||
           a.startsWith("fc") || a.startsWith("fd");
  }
  bool ip = true;
  for (size_t i = 0; i < h.length(); i++) if (!isdigit((unsigned char)h[i]) && h[i] != '.') { ip = false; break; }
  if (ip) return true;
  if (h.indexOf('.') < 0) return true;  // jedno slovo, např. „plugo“
  static const char *localEnds[] = {".local", ".lan", ".home", ".localdomain", ".home.arpa", ".internal", ".fritz.box", ".intranet"};
  for (const char *e : localEnds) if (h.endsWith(e)) return true;
  return false;
}
/** Původ stránky pro WebSocket: jako u Host, ale číselná adresa jen soukromá / tento počítač —
 *  cizí web na veřejné IP (http://203.0.113.5/) se k desce připojit nesmí. */
bool webOriginAllowed(const String &origin) {
  String h = hostOnly(origin);
  if (h.length() == 0) return false;
  bool ip = true;
  for (size_t i = 0; i < h.length(); i++) if (!isdigit((unsigned char)h[i]) && h[i] != '.') { ip = false; break; }
  if (!ip) return webHostAllowed(h);
  IPAddress a;
  if (!a.fromString(h)) return false;
  if (a == WiFi.localIP() || a == WiFi.softAPIP()) return true;
  return a[0] == 10 || a[0] == 127 || (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 192 && a[1] == 168) || (a[0] == 169 && a[1] == 254);
}
static bool requestAllowed() {
  if (!hostAllowed(server.hostHeader())) return false;
  if (server.method() == HTTP_GET) return true;
  String o = server.header("Origin");
  if (o.length() == 0 || o == "null") return o.length() == 0;  // „null“ = sandbox / soubor → ne
  int s = o.indexOf("://");
  if (s >= 0) o = o.substring(s + 3);
  return hostOnly(o) == hostOnly(server.hostHeader());
}
/* ---------- Zámek PINem (v3.3.3) ----------
   PIN (4–8 číslic) chrání všechny ZMĚNY (POST). Prohlížet jde bez PINu. Po zadání PINu dostane
   prohlížeč token (v RAM desky, po restartu se zadává znovu). 5 špatných pokusů = čekání
   30 s, pak 60 s, 120 s … max 15 min. Zapomenutý PIN: nahrát návrh přes USB (USB = fyzický přístup). */
static String sha256Hex(const String &s) {
  uint8_t out[32];
  mbedtls_sha256((const unsigned char *)s.c_str(), s.length(), out, 0);
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", out[i]);
  hex[64] = 0;
  return String(hex);
}
static String randomHex(int bytes) {
  String r;
  for (int i = 0; i < bytes; i++) { char b[3]; sprintf(b, "%02x", (unsigned)(esp_random() & 0xFF)); r += b; }
  return r;
}
static bool sameText(const String &a, const String &b) {  // porovnání bez prozrazení délky shody
  if (a.length() != b.length()) return false;
  uint8_t d = 0;
  for (size_t i = 0; i < a.length(); i++) d |= (uint8_t)(a[i] ^ b[i]);
  return d == 0;
}
static bool pinOn() { return gCfg.pinHash.indexOf(':') > 0; }
static String legacyPinHash(const String &salt, const String &pin) { return salt + ":" + sha256Hex("plugo:" + salt + ":" + pin); }
/** Otisk PINu: 4000× SHA-256 (~desítky ms) — kdo by získal zálohu návrhu, nezkusí 10 000 PINů za mikrosekundy. */
static String pinHashFor(const String &salt, const String &pin) {
  String s = "plugo:" + salt + ":" + pin;
  uint8_t h[32];
  mbedtls_sha256((const unsigned char *)s.c_str(), s.length(), h, 0);
  for (int i = 0; i < 4000; i++) mbedtls_sha256(h, 32, h, 0);
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + i * 2, "%02x", h[i]);
  hex[64] = 0;
  return salt + ":k:" + hex;
}
static String tokens[6];
static uint8_t tokenNext = 0;
static uint8_t pinFails = 0;
static uint32_t pinLockUntil = 0;
// Počet špatných PINů přežije i restart (watchdog, pád) — jinak by šlo desku shodit a počítadlo vynulovat.
RTC_NOINIT_ATTR static uint32_t rtcPinMagic;
RTC_NOINIT_ATTR static uint32_t rtcPinFails;
static constexpr uint32_t kPinMagic = 0x504C5047;  // "PLPG"
static uint32_t pinWaitFor(uint8_t fails) {
  if (fails < 5) return 0;
  uint32_t wait = 30000UL << (fails - 5 > 5 ? 5 : fails - 5);
  return wait > 900000UL ? 900000UL : wait;
}
static void pinFailsSave() { rtcPinFails = pinFails; rtcPinMagic = kPinMagic; }
static void pinFailsRestore() {
  if (rtcPinMagic != kPinMagic || rtcPinFails > 250) { pinFails = 0; pinFailsSave(); return; }
  pinFails = (uint8_t)rtcPinFails;
  uint32_t wait = pinWaitFor(pinFails);
  if (wait) { pinLockUntil = millis() + wait; if (!pinLockUntil) pinLockUntil = 1; }
}
static uint32_t pinWaitSec() {
  if (!pinLockUntil) return 0;
  int32_t left = (int32_t)(pinLockUntil - millis());
  if (left <= 0) {
    pinLockUntil = 0;  // vypršelo — vynulovat, jinak by se po ~25 dnech přetočilo zpět na „čekej“
    return 0;
  }
  return (uint32_t)(left / 1000 + 1);
}
static bool pinCheck(const String &pin);
/** PIN pro nastavení Wi‑Fi přes Bluetooth (stejný PIN a stejné počítadlo špatných pokusů jako web). */
bool webPinCheck(const String &pin) {
  stateLock();
  bool ok = pinCheck(pin);
  stateUnlock();
  return ok;
}
/** Ověří PIN; počítá špatné pokusy. */
static bool pinCheck(const String &pin) {
  if (!pinOn()) return true;
  if (pinWaitSec()) return false;
  String salt = gCfg.pinHash.substring(0, gCfg.pinHash.indexOf(':'));
  bool stretched = gCfg.pinHash.indexOf(":k:") > 0;
  if (sameText(stretched ? pinHashFor(salt, pin) : legacyPinHash(salt, pin), gCfg.pinHash)) { pinFails = 0; pinLockUntil = 0; pinFailsSave(); return true; }
  if (pinFails < 250) pinFails++;
  pinFailsSave();
  if (uint32_t wait = pinWaitFor(pinFails)) {
    pinLockUntil = millis() + wait;
    if (!pinLockUntil) pinLockUntil = 1;
  }
  journalPush("alarm", L("Spatny PIN", "Wrong PIN"));
  return false;
}
static bool tokenOk() {
  String t = server.header("X-Plugo-Token");
  if (t.length() != 32) return false;
  for (const String &k : tokens) if (k.length() && sameText(k, t)) return true;
  return false;
}
static bool authOk() {
  if (!pinOn() || tokenOk()) return true;
  String p = server.header("X-Plugo-Pin");  // nástroje bez prohlížeče (host) posílají PIN přímo
  return p.length() && pinCheck(p);
}
static String newToken() {
  String t = randomHex(16);
  tokens[tokenNext] = t;
  tokenNext = (tokenNext + 1) % 6;
  return t;
}
static void sendNeedPin() {
  JsonDocument d;
  d["ok"] = false;
  d["pin"] = true;
  uint32_t w = pinWaitSec();
  if (w) d["wait"] = w;
  d["error"] = w ? String(L("Moc špatných pokusů — zkus to za ", "Too many wrong tries — try again in ")) + w + " s."
                 : String(L("Změny jsou zamčené PINem. Zadej PIN.", "Changes are locked with a PIN. Enter the PIN."));
  String out;
  serializeJson(d, out);
  sendJson(w ? 429 : 401, out);
}

static void sendForbidden() {
  sendJson(403, L("{\"ok\":false,\"error\":\"Požadavek z cizí stránky — deska ho odmítla.\"}", "{\"ok\":false,\"error\":\"Request from another site — the board refused it.\"}"));
}
/** Obal obsluhy: nejdřív kontrola, kdo se ptá. */
// PIN, tokeny i deník sdílí web s automatikou — kontrola PINu proto až pod zámkem.
static void runLocked(void (*fn)(), bool needAuth) {
  stateLock();
  lockedByWeb = true;
  if (needAuth && !authOk()) sendNeedPin();
  else fn();
  lockedByWeb = false;
  stateUnlock();
}
static std::function<void()> guarded(void (*fn)()) {
  return [fn]() {
    if (!requestAllowed()) { sendForbidden(); return; }
    runLocked(fn, server.method() != HTTP_GET);
  };
}
static std::function<void()> guardedAuth(void (*fn)()) {
  return [fn]() {
    if (!requestAllowed()) { sendForbidden(); return; }
    runLocked(fn, true);
  };
}
/** Hledání (Wi‑Fi, BLE, ESP‑NOW, I2C) zapíná rádia a bere RAM: s PINem jen přihlášeným
 *  a nikdy z cizího webu (<img src="http://plugo.local/api/ble"> pošle Sec-Fetch-Site: cross-site). */
static std::function<void()> guardedScan(void (*fn)()) {
  return [fn]() {
    if (!requestAllowed() || server.header("Sec-Fetch-Site") == "cross-site") { sendForbidden(); return; }
    String o = server.header("Origin");
    if (o.length()) {
      int s = o.indexOf("://");
      if (s >= 0) o = o.substring(s + 3);
      if (hostOnly(o) != hostOnly(server.hostHeader())) { sendForbidden(); return; }
    }
    runLocked(fn, true);
  };
}
static bool otaRefused = false;
static bool otaStarted = false;

static void redirectHome() {
  server.sendHeader("Location", "/");
  server.sendHeader("Cache-Control", "no-store");
  server.send(302, "text/plain", "");
}

// stránka pro připojení k Wi‑Fi: firmware/web/portal.html → portal_page.h (extra_script.py)

static void handlePortal() {
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html; charset=utf-8", PORTAL_HTML);
}

static void redirectPortal() {
  String url = "http://" + WiFi.softAPIP().toString() + "/portal";
  server.sendHeader("Location", url);
  server.sendHeader("Cache-Control", "no-store");
  server.send(302, "text/plain", "portal");
}

static bool readBody(JsonDocument &doc, String &err) {
  String body = server.arg("plain");
  if (body.length() == 0) {
    err = L("Prázdný požadavek.", "Empty request.");
    return false;
  }
  if (body.length() > 65536) {
    err = L("Požadavek je příliš velký.", "The request is too large.");
    return false;
  }
  if (deserializeJson(doc, body)) {
    err = L("JSON nejde přečíst.", "Can't read the JSON.");
    return false;
  }
  return true;
}

static const char APP_ICON_SVG[] PROGMEM = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect width="64" height="64" rx="14" fill="#0e1218"/><rect x="16" y="16" width="32" height="32" rx="5" fill="none" stroke="#e6a23c" stroke-width="4"/><path d="M24 8v8M32 8v8M40 8v8M24 48v8M32 48v8M40 48v8M8 24h8M8 32h8M8 40h8M48 24h8M48 32h8M48 40h8" stroke="#e6a23c" stroke-width="3" stroke-linecap="round"/><circle cx="32" cy="32" r="6" fill="#3e9bff"/></svg>)SVG";
static const char APP_MANIFEST[] PROGMEM = R"JSON({"name":"Plugo","short_name":"Plugo","start_url":"/","display":"standalone","background_color":"#0e1218","theme_color":"#0e1218","icons":[{"src":"/icon.svg","sizes":"any","type":"image/svg+xml","purpose":"any"}]})JSON";

static void handleIndex() {
  server.sendHeader("Cache-Control", "no-store");
  // stránka je v desce zkomprimovaná (gzip) — šetří ~440 kB flash, ať se vejde i na 4MB desky
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html; charset=utf-8", (const char *)INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}

static void handleConfigGet() {
  sendJson(200, configToJson(gCfg, true));
}

static void handleConfigPost() {
  String body = server.arg("plain");
  Serial.printf("config %u B\n", (unsigned)body.length());
  if (body.length() == 0 || body.length() > 65536) {
    sendJson(400, L("{\"ok\":false,\"error\":\"Prázdné nebo velké nastavení.\"}", "{\"ok\":false,\"error\":\"The settings are empty or too large.\"}"));
    return;
  }
  // Málo RAM (Bluetooth zabírá ~50 kB)? Uvolni ho; bleSensorsLoop ho za sekundu zase zapne.
  if (ESP.getMaxAllocHeap() < body.length() * 4 + 40000) bleSensorsRelease();
  AppConfig next;
  String err;
  if (!parseConfig(body, next, err)) {
    JsonDocument e;
    e["ok"] = false;
    e["error"] = err;
    String out;
    serializeJson(e, out);
    sendJson(400, out);
    return;
  }
  if (next.bakeId.length() == 0) next.bakeId = gCfg.bakeId;
  bool apChanged = false;
  // Hesla stránka nedostává (configToJson(…, true)) — prázdné heslo u stejné sítě = beze změny.
  if (next.pass.length() == 0 && next.ssid == gCfg.ssid) next.pass = gCfg.pass;
  if (next.apPass.length() == 0) next.apPass = gCfg.apPass;
  next.pinHash = gCfg.pinHash;  // PIN se mění jen přes /api/pin  // zrušit jde jen pole „apPassClear“
  {
    JsonDocument filter, f;
    filter["wifi"]["apPassClear"] = true;
    filter["apPassClear"] = true;
    filter["espnow"]["groupSet"] = true;
    filter["blocks"][0]["id"] = true;
    filter["blocks"][0]["targetSet"] = true;
    filter["blocks"][0]["tokenSet"] = true;
    bool fok = !deserializeJson(f, body, DeserializationOption::Filter(filter));
    if (!fok) {  // málo paměti: radši neuložit než potichu smazat skrytá tajemství
      sendJson(503, L("{\"ok\":false,\"error\":\"Deska má málo paměti — zkus uložit znovu.\"}", "{\"ok\":false,\"error\":\"The board is low on memory — try saving again.\"}"));
      return;
    }
    if (fok && ((f["wifi"]["apPassClear"] | false) || (f["apPassClear"] | false)))
      next.apPass = "";
    // Skupinu ESP-NOW a adresu webhooku stránka bez PINu nedostává — „…Set“ a prázdné = beze změny.
    if (fok && next.espnowGroup.length() == 0 && (f["espnow"]["groupSet"] | false)) next.espnowGroup = gCfg.espnowGroup;
    if (fok) {
      for (JsonObject fb : f["blocks"].as<JsonArray>()) {
        bool keepT = fb["targetSet"] | false, keepK = fb["tokenSet"] | false;
        if (!keepT && !keepK) continue;
        String id = fb["id"] | "";
        for (auto &nb : next.blocks) {
          if (nb.id != id || nb.kind != Kind::Notify) continue;
          for (auto &ob : gCfg.blocks) {
            if (ob.id != nb.id || ob.kind != Kind::Notify || ob.source != nb.source) continue;
            if (keepT && !nb.nTarget.length()) nb.nTarget = ob.nTarget;
            if (keepK && !nb.nToken.length()) nb.nToken = ob.nToken;
            break;
          }
        }
      }
    }
  }
  if (next.mqttPass.length() == 0 && next.mqttUser == gCfg.mqttUser && next.mqttHost == gCfg.mqttHost) next.mqttPass = gCfg.mqttPass;
  // token Telegramu stránka nedostává — prázdný u stejné karty = beze změny
  for (auto &nb : next.blocks) {
    if (nb.kind != Kind::Notify || nb.source != "telegram" || nb.nToken.length()) continue;
    for (auto &ob : gCfg.blocks)
      if (ob.id == nb.id && ob.kind == Kind::Notify && ob.source == "telegram") { nb.nToken = ob.nToken; break; }
  }
  apChanged = next.apPass != gCfg.apPass || next.pass != gCfg.pass;
  bool tzChanged = next.tz != gCfg.tz;
  gCfg = next;
  if (tzChanged) netApplyTz();
  engineNoteConfig();
  mqttOnConfig();
  requestSave();
  journalPush("config", L("Ulozeno", "Saved"));
  wsBroadcastJournal();
  sendJson(200, "{\"ok\":true}");
  if (apChanged) { delay(50); netApRefresh(); }  // až po odpovědi — nové heslo odpojí telefony na síti desky
}

static void handleJournal() {
  JsonDocument doc;
  doc["ok"] = true;
  journalWriteJson(doc["items"].to<JsonArray>(), 40);
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleHistory() {
  JsonDocument doc;
  doc["ok"] = true;
  String id = server.arg("id");
  bool longRange = server.arg("range") == "long";
  doc["have"] = engineWriteHistory(id, longRange, doc.as<JsonObject>());
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

/* v3.3 záznamy čidel */
static void handleLog() {
  JsonDocument doc;
  doc["ok"] = true;
  uint32_t from = (uint32_t)server.arg("from").toInt();
  int maxPts = server.hasArg("max") ? server.arg("max").toInt() : 400;
  if (maxPts > 1500) maxPts = 1500;
  doc["have"] = datalogWriteJson(server.arg("id"), from, maxPts, doc.as<JsonObject>());
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}
static void csvAppend(String &buf, uint32_t t, float v) {
  time_t tt = t;
  struct tm lt;
  localtime_r(&tt, &lt);
  char row[48];
  strftime(row, sizeof(row), "%Y-%m-%d %H:%M;", &lt);
  buf += row;
  String val = String(v, 2);
#if !defined(PLUGO_LANG_EN)
  val.replace(".", ",");  // český Excel
#endif
  buf += val;
  buf += "\r\n";
}
static void handleLogCsv() {
  String id = server.arg("id");
  String head;
  {
    const Block *b = nullptr;
    for (auto &x : gCfg.blocks) if (x.id == id) b = &x;
    if (!b) { server.send(404, "text/plain", "nenalezeno"); return; }
    head = b->name;  // kopie — ukazatel do gCfg po puštění zámku neplatí
  }
  String safe = id;
  for (size_t i = 0; i < safe.length(); i++) if (!isalnum((unsigned char)safe[i])) safe[i] = (char)95;
  server.sendHeader("Content-Disposition", "attachment; filename=\"zaznam-" + safe + ".csv\"");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  // Excel: =,+,-,@ na začátku = vzorec; ; a konce řádků rozbijí sloupce
  head.replace(";", ",");
  head.replace("\r", " ");
  head.replace("\n", " ");
  head.replace("\"", "'");
  if (head.length() && strchr("=+-@\t", head[0])) head = "'" + head;
  String buf = String("\xEF\xBB\xBF") + L("čas;", "time;") + head + "\r\n";
  // Čte se po kouscích pod zámkem, posílá bez něj (pomalý klient nesmí držet automatiku);
  // soubor je mezi kousky zavřený, takže zápis/přestavba záznamů mezitím nic nerozbije.
  static uint32_t ts[48];
  static float vs[48];
  uint32_t pos = 0;
  bool started = false;
  for (;;) {
    int n = datalogSlice(id, pos, ts, vs, 48);
    for (int i = 0; i < n; i++) csvAppend(buf, ts[i], vs[i]);
    pos += n;
    bool last = n == 0 || pos > 700000;
    if (buf.length() > 1400 || last) {
      if (lockedByWeb) stateUnlock();
      if (!started) { server.send(200, "text/csv; charset=utf-8", ""); started = true; }
      if (buf.length()) server.sendContent(buf);
      if (last) server.sendContent("");
      bool gone = !server.client().connected();
      if (lockedByWeb) stateLock();
      buf = "";
      if (gone) return;  // klient odešel — nedočítat statisíce záznamů
    }
    if (last) return;
  }
}
static void handleLogClear() {
  bool ok = datalogClear(server.arg("id"));
  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false}");
}
static void handleFs() {
  JsonDocument doc;
  doc["ok"] = true;
  datalogStats(doc.as<JsonObject>());
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleDoseHistory() {
  JsonDocument doc;
  doc["ok"] = true;
  JsonArray items = doc["items"].to<JsonArray>();
  doserWriteHistory(items);
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleState() {
  JsonDocument doc;
  doc["secondOfDay"] = engineSecondOfDay();
  doc["timeSource"] = engineTimeSource();
  doc["uptime"] = millis() / 1000;
  doc["ip"] = WiFi.softAPIP().toString();
  doc["staIp"] = netStaIp();
  doc["ap"] = netApName();
  doc["sta"] = netConnected();
  doc["apSecured"] = netApSecured();
  doc["pin"] = pinOn();
  doc["auth"] = !pinOn() || tokenOk();
  doc["wifiSsid"] = gCfg.ssid;
  if (netConnected()) doc["wifiRssi"] = WiFi.RSSI();
  doc["version"] = ESP_OS_VERSION;
  doc["author"] = "Plugo (c) 2026 Tonda Skolas";
  doc["board"] = boardId();
  doc["chip"] = boardChipName();
  doc["heap"] = ESP.getFreeHeap();
  boardCapacity(doc["cap"].to<JsonObject>());
  JsonObject sim = doc["pwmSim"].to<JsonObject>();
  sim["active"] = enginePwmSimActive();
  sim["minute"] = enginePwmSimMinute();
  sim["leftMs"] = enginePwmSimLeftMs();
  doc["feedLeft"] = engineFeedLeftSec();
  engineWriteState(doc["blocks"].to<JsonObject>());
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleTime() {
  JsonDocument doc;
  String err;
  if (!readBody(doc, err)) {
    sendJson(400, L("{\"ok\":false,\"error\":\"Cas nejde precist.\"}", "{\"ok\":false,\"error\":\"Can't read the time.\"}"));
    return;
  }
  const char *source = doc["source"] | "";
  if (!strcmp(source, "ntp")) {
    if (!engineUseNetworkTime()) {
      sendJson(400, L("{\"ok\":false,\"error\":\"Čas ze sítě ještě není.\"}", "{\"ok\":false,\"error\":\"No network time yet.\"}"));
      return;
    }
  } else {
    engineSetManualTime(doc["secondOfDay"] | 0);
  }
  sendJson(200, "{\"ok\":true}");
}

static void handleWifi() {
  JsonDocument doc;
  String err;
  if (!readBody(doc, err)) { sendJson(400, "{\"ok\":false,\"error\":\"" + err + "\"}"); return; }  // dřív „ok“ i na nesmysl
  {
    String oldSsid = gCfg.ssid;
    if (!doc["ssid"].isNull()) gCfg.ssid = doc["ssid"].as<String>().substring(0, 32);
    if (!doc["password"].isNull()) {
      String p = doc["password"].as<String>().substring(0, 64);
      // prázdné heslo u stejné sítě = stránka ho jen nezná (deska ho neposílá) → ponechat
      if (p.length() || gCfg.ssid != oldSsid) gCfg.pass = p;
    }
    if (!doc["static"].isNull()) gCfg.wifiStatic = !!doc["static"];
    if (!doc["ip"].isNull()) gCfg.wifiIp = doc["ip"].as<String>().substring(0, 15);
    if (!doc["gateway"].isNull()) gCfg.wifiGateway = doc["gateway"].as<String>().substring(0, 15);
    if (!doc["mask"].isNull()) gCfg.wifiMask = doc["mask"].as<String>().substring(0, 15);
    if (!doc["dns"].isNull()) gCfg.wifiDns = doc["dns"].as<String>().substring(0, 15);
    saveNow();
  }
  sendJson(200, "{\"ok\":true}");  // nejdřív odpověď — změna sítě může telefon odpojit
  delay(50);
  netConnectSta();
}

static void handlePwmSim() {
  JsonDocument doc;
  String err;
  if (!readBody(doc, err)) {
    sendJson(400, L("{\"ok\":false,\"error\":\"Pozadavek nejde precist.\"}", "{\"ok\":false,\"error\":\"Can't read the request.\"}"));
    return;
  }
  if (doc["stop"] | false) {
    engineStopPwmSim();
    sendJson(200, "{\"ok\":true,\"active\":false}");
    return;
  }
  uint32_t seconds = doc["seconds"] | 30;
  if (seconds != 20 && seconds != 30 && seconds != 40 && seconds != 90) seconds = 30;
  String ids[12];
  int idCount = 0;
  if (doc["ids"].is<JsonArray>()) {
    for (JsonVariant v : doc["ids"].as<JsonArray>()) {
      if (idCount >= 12) break;
      String id = v.as<String>();
      id.trim();
      if (!id.length()) continue;
      ids[idCount++] = id.substring(0, 16);
    }
  }
  if (!idCount) {
    sendJson(400, L("{\"ok\":false,\"error\":\"Vyberte alespon jeden kanal.\"}", "{\"ok\":false,\"error\":\"Pick at least one channel.\"}"));
    return;
  }
  engineStartPwmSim(ids, idCount, seconds * 1000UL);
  sendJson(200, "{\"ok\":true,\"active\":true}");
}

// v3: /api/i2c-scan?sda=8&scl=9 — co je připojené na I2C
static bool pinFree(int pin) {
  for (auto &b : gCfg.blocks) {
    if (b.pin == pin || b.pin2 == pin) return false;
  }
  return true;
}

static void handleI2cScan() {
  int sda = server.hasArg("sda") ? server.arg("sda").toInt() : 8;
  int scl = server.hasArg("scl") ? server.arg("scl").toInt() : 9;
  bool busSet = false;
  for (auto &b : gCfg.blocks) {
    bool i2cDisplay = b.kind == Kind::Display && (b.source == "ssd1306" || b.source == "lcd1602" || b.source == "lcd2004" || b.source.length() == 0);
    if ((b.kind == Kind::Sensor && sensorIsI2c(b.source)) || i2cDisplay || b.kind == Kind::I2cExpander || b.kind == Kind::I2cBus || b.kind == Kind::Ads1115) busSet = true;
  }
  if (!busSet && (!pinFree(sda) || !pinFree(scl))) {
    sendJson(409, L("{\"error\":\"Piny jsou obsazené jiným prvkem.\"}", "{\"code\":\"pins_busy\",\"error\":\"The pins are used by another part.\"}"));
    return;
  }
  uint8_t found[32];
  int usedSda = sda, usedScl = scl;
  int n = sensorsI2cScan(sda, scl, found, 32, usedSda, usedScl);
  JsonDocument doc;
  doc["sda"] = usedSda;
  doc["scl"] = usedScl;
  JsonArray arr = doc["found"].to<JsonArray>();
  for (int i = 0; i < n; i++) arr.add(found[i]);
  if (n < 0) doc["error"] = L("Neplatné piny.", "Invalid pins.");
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

// v3: POST /api/notify-test?id=… — zkušební zpráva
static void handleNotifyTest() {
  String id = server.arg("id");
  for (auto &b : gCfg.blocks) {
    if (b.id != id || b.kind != Kind::Notify) continue;
    if (!netConnected()) {
      sendJson(409, L("{\"error\":\"Deska není připojená k internetu (Wi-Fi).\"}", "{\"error\":\"The board isn't connected to the internet (Wi-Fi).\"}"));
      return;
    }
    if (notifyBusy()) {
      sendJson(429, L("{\"error\":\"Zpráva se ještě odesílá — zkus to za chvíli.\"}", "{\"error\":\"A message is still being sent — try again in a moment.\"}"));
      return;
    }
    bool ok = notifySendNow(b, L("Zkušební zpráva z Plugo — funguje to! 🎉", "Test message from Plugo — it works! 🎉"));
    sendJson(ok ? 200 : 400, ok ? "{\"ok\":true}" : L("{\"error\":\"Chybí téma / chat id / token.\"}", "{\"error\":\"Topic / chat id / token is missing.\"}"));
    return;
  }
  sendJson(404, L("{\"error\":\"Neznámá karta.\"}", "{\"error\":\"Unknown card.\"}"));
}

// v3.1: příkaz pro výstup — cvaknutí, najetí na nulu, stop… (?id=&cmd=&value=)
static void handleCmd() {
  String err;
  bool ok = motionCommand(server.arg("id"), server.arg("cmd"), server.arg("value").toFloat(), err);
  if (ok) {
    engineKick();
    sendJson(200, "{\"ok\":true}");
    return;
  }
  JsonDocument doc;
  doc["error"] = err;
  String out;
  serializeJson(doc, out);
  sendJson(400, out);
}

// POST /api/feed?min=N — „Krmení“: zastav karty s feedPause na N minut (0 = ukončit)
static void handleFeed() {
  engineFeed(server.arg("min").toInt());
  engineKick();
  sendJson(200, "{\"ok\":true}");
}

static void handleEspnow() { sendJson(200, espnowJson()); }

static void handleBle() {
  sendJson(200, bleSensorsJson());
}

static void handleScan() {
  if (!scanning) {
    WiFi.scanNetworks(true);
    scanning = true;
    sendJson(200, "{\"scanning\":true,\"networks\":[]}");
    return;
  }
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    sendJson(200, "{\"scanning\":true,\"networks\":[]}");
    return;
  }
  scanning = false;
  JsonDocument doc;
  doc["scanning"] = false;
  JsonArray arr = doc["networks"].to<JsonArray>();
  if (n > 0) {
    for (int i = 0; i < n && i < 20; i++) {
      JsonObject o = arr.add<JsonObject>();
      o["ssid"] = WiFi.SSID(i);
      o["rssi"] = WiFi.RSSI(i);
      o["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
    }
  }
  WiFi.scanDelete();
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleReboot() {
  sendJson(200, "{\"ok\":true}");
  delay(200);
  saveNow();
  datalogFlushAll();
  ESP.restart();
}

static void handleReset() {
  cancelSave();
  LittleFS.remove("/config.json");
  // odpověď bez puštění zámku — jinak by ukládání v hlavní smyčce stihlo návrh zapsat znovu
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", "{\"ok\":true}");
  delay(200);
  datalogFlushAll();
  LittleFS.remove("/config.json");
  ESP.restart();
}

static void handleOtaDone() {
  if (!boardHasOtaSlot()) {
    sendJson(409, L("{\"ok\":false,\"error\":\"Deska je nahraná s rozdělením „víc místa“ (bez zálohy programu), takže aktualizace přes Wi‑Fi nejde. Nahraj nový firmware přes USB na stránce Nahrát do desky.\"}", "{\"ok\":false,\"error\":\"The board was uploaded with the “more space” layout (no program backup), so updating over Wi‑Fi isn't possible. Upload new firmware over USB on the Upload to the board page.\"}"));
    return;
  }
  bool ok = !Update.hasError() && Update.isFinished();
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false}");
  if (ok) {
    delay(250);
    datalogFlushAll();
    ESP.restart();
  }
}

static void handleOtaUpload() {
  if (!server.hasUpload()) return;  // tělo bez formuláře (dřív pád desky na prázdném ukazateli)
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    otaStarted = true;
    stateLock();  // PIN a tokeny sdílí s automatikou
    otaRefused = !requestAllowed() || !authOk();
    stateUnlock();
  }
  if (otaRefused) return;  // nahrání z cizí stránky se nezapíše
  if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();  // přerušené nahrání — nic nepřepnout
    otaStarted = false;
    Serial.println("OTA preruseno");
    return;
  }
  if (up.status == UPLOAD_FILE_START) {
    Serial.println("OTA zacatek");
    if (!boardHasOtaSlot()) { Serial.println("OTA: neni druhe misto na program"); return; }
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
    delay(0);
  } else if (up.status == UPLOAD_FILE_END) {
    if (!Update.end(true)) Update.printError(Serial);
    else Serial.println("OTA hotovo");
  }
}

static void webTask(void *);
void webBegin() {
  pinFailsRestore();
  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  dnsServer.setTTL(0);
  dnsServer.start(53, "*", WiFi.softAPIP());
  server.on("/", HTTP_GET, handleIndex);
  server.on("/portal", HTTP_GET, handlePortal);
  server.on("/favicon.ico", HTTP_GET, []() { server.send(204); });
  server.on("/icon.svg", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "max-age=86400");
    server.send_P(200, "image/svg+xml", APP_ICON_SVG);
  });
  server.on("/manifest.webmanifest", HTTP_GET, []() { server.send_P(200, "application/manifest+json", APP_MANIFEST); });
  server.on("/api/config", HTTP_GET, guarded(handleConfigGet));
  server.on("/api/config", HTTP_POST, guarded(handleConfigPost));
  server.on("/api/dose-history", HTTP_GET, guarded(handleDoseHistory));
  server.on("/api/journal", HTTP_GET, guarded(handleJournal));
  server.on("/api/history", HTTP_GET, guarded(handleHistory));
  server.on("/api/log", HTTP_GET, guarded(handleLog));
  server.on("/api/log.csv", HTTP_GET, guarded(handleLogCsv));
  server.on("/api/log-clear", HTTP_POST, guarded(handleLogClear));
  server.on("/api/fs", HTTP_GET, guarded(handleFs));
  server.on("/api/state", HTTP_GET, guarded(handleState));
  server.on("/api/time", HTTP_POST, guarded(handleTime));
  server.on("/api/wifi", HTTP_POST, guarded(handleWifi));
  server.on("/api/pwm-sim", HTTP_POST, guarded(handlePwmSim));
  server.on("/api/scan", HTTP_GET, guardedScan(handleScan));
  server.on("/api/ble", HTTP_GET, guardedScan(handleBle));
  server.on("/api/espnow", HTTP_GET, guardedScan(handleEspnow));
  server.on("/api/i2c-scan", HTTP_GET, guardedScan(handleI2cScan));
  server.on("/api/notify-test", HTTP_POST, guarded(handleNotifyTest));
  server.on("/api/cmd", HTTP_POST, guarded(handleCmd));
  server.on("/api/feed", HTTP_POST, guarded(handleFeed));
  server.on("/api/reboot", HTTP_POST, guarded(handleReboot));
  server.on("/api/reset", HTTP_POST, guarded(handleReset));
  server.on("/api/ota", HTTP_POST, []() {
    // PIN a původ se ověřily už na začátku nahrávání (handleOtaUpload) — podruhé by se špatný PIN počítal 2×
    bool started = otaStarted, refused = otaRefused;
    otaStarted = false;
    otaRefused = false;
    if (!requestAllowed()) { sendForbidden(); return; }
    if (refused) { sendNeedPin(); return; }
    // příznaky mohou zbýt z přerušeného nahrávání — tento požadavek musí mít oprávnění sám
    // (správný PIN/token se tu nepočítá jako další pokus; špatný se dřív odmítl už na začátku)
    if (!started) {  // prázdný požadavek bez souboru dřív vrátil „OK“ a restartoval desku
      sendJson(400, L("{\"ok\":false,\"error\":\"Chybí soubor firmwaru.\"}", "{\"ok\":false,\"error\":\"The firmware file is missing.\"}"));
      return;
    }
    runLocked([]() {
      if (!authOk()) { Update.abort(); sendNeedPin(); return; }
      handleOtaDone();
    }, false);
  }, handleOtaUpload);
  server.on("/api/logout", HTTP_POST, []() {  // „Zamknout tenhle prohlížeč“ zruší i token v desce
    if (!requestAllowed()) { sendForbidden(); return; }
    runLocked([]() {
      String t = server.header("X-Plugo-Token");
      for (String &k : tokens) if (k.length() && t.length() == 32 && sameText(k, t)) k = "";
      sendJson(200, "{\"ok\":true}");
    }, false);
  });
  server.on("/api/login", HTTP_POST, []() {
    if (!requestAllowed()) { sendForbidden(); return; }
    runLocked([]() {
      JsonDocument doc;
      String err;
      String pin = readBody(doc, err) ? String(doc["pin"] | "") : String();
      if (!pinOn()) { sendJson(200, "{\"ok\":true,\"token\":\"\"}"); return; }
      if (pin.length() == 0) { sendJson(400, L("{\"ok\":false,\"error\":\"Zadej PIN.\"}", "{\"ok\":false,\"error\":\"Enter the PIN.\"}")); return; }
      if (!pinCheck(pin)) { sendNeedPin(); return; }
      sendJson(200, String("{\"ok\":true,\"token\":\"") + newToken() + "\"}");
    }, false);
  });
  server.on("/api/pin", HTTP_POST, guarded([]() {
    JsonDocument doc;
    String err;
    if (!readBody(doc, err)) { sendJson(400, "{\"ok\":false}"); return; }
    String pin = doc["pin"] | "";
    bool digits = pin.length() >= 4 && pin.length() <= 8;
    for (size_t i = 0; i < pin.length(); i++) if (!isdigit((unsigned char)pin[i])) digits = false;
    if (pin.length() && !digits) {
      sendJson(400, L("{\"ok\":false,\"error\":\"PIN musí mít 4 až 8 číslic.\"}", "{\"ok\":false,\"error\":\"The PIN must have 4 to 8 digits.\"}"));
      return;
    }
    for (String &k : tokens) k = "";  // starý PIN → všichni se přihlásí znovu
    pinFails = 0;  // nový PIN = čisté počítadlo špatných pokusů
    pinLockUntil = 0;
    pinFailsSave();
    if (pin.length()) {
      String salt = randomHex(8);
      gCfg.pinHash = pinHashFor(salt, pin);
    } else {
      gCfg.pinHash = "";
    }
    saveNow();
    journalPush("config", pin.length() ? L("PIN nastaven", "PIN set") : L("PIN zrusen", "PIN removed"));
    sendJson(200, String("{\"ok\":true,\"token\":\"") + (pin.length() ? newToken() : String()) + "\"}");
  }));
  static const char *hdrs[] = {"Origin", "X-Plugo-Token", "X-Plugo-Pin", "Sec-Fetch-Site"};
  server.collectHeaders(hdrs, 4);
  const char *captive[] = {"/generate_204", "/gen_204", "/hotspot-detect.html", "/connecttest.txt", "/ncsi.txt", "/fwlink"};
  for (const char *path : captive) server.on(path, HTTP_ANY, redirectPortal);
  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) {
      sendOptions();
      return;
    }
    if (server.uri().startsWith("/api")) {
      sendJson(404, L("{\"ok\":false,\"error\":\"Nenalezeno.\"}", "{\"ok\":false,\"error\":\"Not found.\"}"));
      return;
    }
    redirectHome();
  });
  server.begin();
  if (!gLock) gLock = xSemaphoreCreateRecursiveMutex();
  stateLock();  // web čeká, než setup() dokončí start (čidla, automatika, MQTT) — pustí ho webReady()
  xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 1, nullptr, ARDUINO_RUNNING_CORE);
}

void webReady() { stateUnlock(); }

/** Web ve vlastním vlákně: pomalý nebo zaseklý prohlížeč už nezdrží automatiku (dřív 3 spojení = >30 s stání). */
static void webTask(void *) {
  for (;;) {
    server.handleClient();
    dnsServer.processNextRequest();
    vTaskDelay(1);
  }
}

void webLoop() {}  // obsluhu dělá webTask
