#include "web.h"

#include <DNSServer.h>
#include <LittleFS.h>
#include <Update.h>
#include <WebServer.h>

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
#include "journal.h"
#include "sensors.h"
#include "notify.h"
#include "ws.h"
#include "motion.h"

static WebServer server(80);
static DNSServer dnsServer;
static bool scanning = false;

static void sendJson(int code, const String &body) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json; charset=utf-8", body);
}

static void sendOptions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(204);
}

static void redirectHome() {
  server.sendHeader("Location", "/");
  server.sendHeader("Cache-Control", "no-store");
  server.send(302, "text/plain", "");
}

static const char PORTAL_HTML[] PROGMEM = R"PORTAL(<!DOCTYPE html>
<html lang="cs">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="dark">
<title>ESP OS — přihlášení</title>
<style>
body { margin: 0; font-family: "Segoe UI", system-ui, sans-serif; background: #0e1218; color: #e8eef6; }
main { max-width: 420px; margin: 0 auto; padding: 24px 16px 48px; }
h1 { font-size: 22px; margin: 0 0 8px; }
p { color: #93a0b4; line-height: 1.4; }
label { display: block; margin: 12px 0; color: #93a0b4; font-size: 13px; }
input, button { width: 100%; box-sizing: border-box; font: inherit; color: inherit; background: #222a38; border: 1px solid #2c3648; border-radius: 12px; padding: 12px 14px; min-height: 44px; }
button { cursor: pointer; margin-top: 8px; }
button.primary { background: #e6a23c; color: #1c1408; border-color: #e6a23c; font-weight: 700; }
.nets { display: flex; flex-direction: column; gap: 8px; margin: 8px 0 16px; }
.nets button { text-align: left; }
#msg { min-height: 1.2em; }
a { color: #e6a23c; }
</style>
</head>
<body>
<main>
<h1>ESP OS</h1>
<p>Přihlas desku do domácí Wi-Fi. Hodiny se pak vezmou samy ze sítě a čidla půjdou testovat na opravdové ploše.</p>
<div class="nets" id="nets"></div>
<label>Název sítě<input id="ssid" maxlength="32" autocomplete="off"></label>
<label>Heslo<input id="pass" type="password" maxlength="64" autocomplete="off"></label>
<button class="primary" type="button" id="go">Připojit</button>
<button type="button" id="scan">Vyhledat sítě</button>
<p id="msg"></p>
<p><a href="/">Otevřít plochu</a></p>
</main>
<script>
const msg = document.getElementById("msg");
const ssid = document.getElementById("ssid");
function say(text) { msg.textContent = text; }
async function loadNets() {
  say("Hledám sítě…");
  let data = { scanning: true, networks: [] };
  for (let i = 0; i < 12; i++) {
    const res = await fetch("/api/scan");
    data = await res.json();
    if (!data.scanning) break;
    await new Promise((r) => setTimeout(r, 800));
  }
  const box = document.getElementById("nets");
  box.innerHTML = "";
  (data.networks || []).forEach((n) => {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = n.ssid + "  " + n.rssi + " dBm";
    b.onclick = () => { ssid.value = n.ssid; };
    box.appendChild(b);
  });
  say((data.networks || []).length ? "Vyber síť a zadej heslo." : "Žádná síť se nenašla. Zkus to znovu.");
}
document.getElementById("scan").onclick = loadNets;
document.getElementById("go").onclick = async () => {
  const name = ssid.value.trim();
  if (!name) { say("Chybí název sítě."); return; }
  say("Připojuji…");
  await fetch("/api/wifi", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ ssid: name, password: document.getElementById("pass").value }) });
  for (let i = 0; i < 20; i++) {
    await new Promise((r) => setTimeout(r, 1000));
    const state = await fetch("/api/state").then((r) => r.json()).catch(() => null);
    if (state && state.sta) {
      const time = state.timeSource === "ntp" ? "Hodiny už jdou ze sítě." : "Hodiny se ze sítě teprve stahují.";
      say("Připojeno, adresa " + state.staIp + ". " + time);
      return;
    }
  }
  say("Síť se nepřipojila. Zkontroluj heslo.");
};
say("Zadej síť ručně, nebo klepni na Vyhledat sítě (během hledání se AP může na chvíli rozpadnout).");
</script>
</body>
</html>)PORTAL";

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
    err = "Prázdný požadavek.";
    return false;
  }
  if (body.length() > 65536) {
    err = "Požadavek je příliš velký.";
    return false;
  }
  if (deserializeJson(doc, body)) {
    err = "JSON nejde přečíst.";
    return false;
  }
  return true;
}

static const char APP_ICON_SVG[] PROGMEM = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect width="64" height="64" rx="14" fill="#0e1218"/><rect x="16" y="16" width="32" height="32" rx="5" fill="none" stroke="#e6a23c" stroke-width="4"/><path d="M24 8v8M32 8v8M40 8v8M24 48v8M32 48v8M40 48v8M8 24h8M8 32h8M8 40h8M48 24h8M48 32h8M48 40h8" stroke="#e6a23c" stroke-width="3" stroke-linecap="round"/><circle cx="32" cy="32" r="6" fill="#3e9bff"/></svg>)SVG";
static const char APP_MANIFEST[] PROGMEM = R"JSON({"name":"ESP OS","short_name":"ESP OS","start_url":"/","display":"standalone","background_color":"#0e1218","theme_color":"#0e1218","icons":[{"src":"/icon.svg","sizes":"any","type":"image/svg+xml","purpose":"any"}]})JSON";

static void handleIndex() {
  server.sendHeader("Cache-Control", "no-store");
  // stránka je v desce zkomprimovaná (gzip) — šetří ~440 kB flash, ať se vejde i na 4MB desky
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html; charset=utf-8", (const char *)INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}

static void handleConfigGet() {
  sendJson(200, configToJson(gCfg));
}

static void handleConfigPost() {
  String body = server.arg("plain");
  Serial.printf("config %u B\n", (unsigned)body.length());
  if (body.length() == 0 || body.length() > 65536) {
    sendJson(400, "{\"ok\":false,\"error\":\"Prázdné nebo velké nastavení.\"}");
    return;
  }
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
  gCfg = next;
  engineNoteConfig();
  mqttOnConfig();
  requestSave();
  journalPush("config", "Ulozeno");
  wsBroadcastJournal();
  sendJson(200, "{\"ok\":true}");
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
struct CsvCtx { String buf; };
static void csvRow(uint32_t t, float v, void *c) {
  CsvCtx *x = (CsvCtx *)c;
  time_t tt = t;
  struct tm lt;
  localtime_r(&tt, &lt);
  char row[48];
  strftime(row, sizeof(row), "%Y-%m-%d %H:%M;", &lt);
  x->buf += row;
  String val = String(v, 2);
  val.replace(".", ",");  // český Excel
  x->buf += val;
  x->buf += "\r\n";
  if (x->buf.length() > 1400) {
    server.sendContent(x->buf);
    x->buf = "";
  }
}
static void handleLogCsv() {
  String id = server.arg("id");
  const Block *b = nullptr;
  for (auto &x : gCfg.blocks) if (x.id == id) b = &x;
  if (!b) { server.send(404, "text/plain", "nenalezeno"); return; }
  String safe = id;
  for (size_t i = 0; i < safe.length(); i++) if (!isalnum((unsigned char)safe[i])) safe[i] = (char)95;
  server.sendHeader("Content-Disposition", "attachment; filename=\"zaznam-" + safe + ".csv\"");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/csv; charset=utf-8", "");
  CsvCtx ctx;
  ctx.buf = String("\xEF\xBB\xBF") + "čas;" + b->name + "\r\n";
  datalogEach(id, csvRow, &ctx);
  if (ctx.buf.length()) server.sendContent(ctx.buf);
  server.sendContent("");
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
  doc["version"] = ESP_OS_VERSION;
  doc["board"] = boardId();
  doc["chip"] = boardChipName();
  doc["heap"] = ESP.getFreeHeap();
  JsonObject sim = doc["pwmSim"].to<JsonObject>();
  sim["active"] = enginePwmSimActive();
  sim["minute"] = enginePwmSimMinute();
  sim["leftMs"] = enginePwmSimLeftMs();
  engineWriteState(doc["blocks"].to<JsonObject>());
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleTime() {
  JsonDocument doc;
  String err;
  if (!readBody(doc, err)) {
    sendJson(400, "{\"ok\":false,\"error\":\"Cas nejde precist.\"}");
    return;
  }
  const char *source = doc["source"] | "";
  if (!strcmp(source, "ntp")) {
    if (!engineUseNetworkTime()) {
      sendJson(400, "{\"ok\":false,\"error\":\"Čas ze sítě ještě není.\"}");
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
  if (readBody(doc, err)) {
    if (!doc["ssid"].isNull()) gCfg.ssid = doc["ssid"].as<String>().substring(0, 32);
    if (!doc["password"].isNull()) gCfg.pass = doc["password"].as<String>().substring(0, 64);
    if (!doc["static"].isNull()) gCfg.wifiStatic = !!doc["static"];
    if (!doc["ip"].isNull()) gCfg.wifiIp = doc["ip"].as<String>().substring(0, 15);
    if (!doc["gateway"].isNull()) gCfg.wifiGateway = doc["gateway"].as<String>().substring(0, 15);
    if (!doc["mask"].isNull()) gCfg.wifiMask = doc["mask"].as<String>().substring(0, 15);
    if (!doc["dns"].isNull()) gCfg.wifiDns = doc["dns"].as<String>().substring(0, 15);
    saveNow();
  }
  netConnectSta();
  sendJson(200, "{\"ok\":true}");
}

static void handlePwmSim() {
  JsonDocument doc;
  String err;
  if (!readBody(doc, err)) {
    sendJson(400, "{\"ok\":false,\"error\":\"Pozadavek nejde precist.\"}");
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
    sendJson(400, "{\"ok\":false,\"error\":\"Vyberte alespon jeden kanal.\"}");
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
    if ((b.kind == Kind::Sensor && sensorIsI2c(b.source)) || b.kind == Kind::Display || b.kind == Kind::I2cExpander || b.kind == Kind::I2cBus || b.kind == Kind::Ads1115) busSet = true;
  }
  if (!busSet && (!pinFree(sda) || !pinFree(scl))) {
    sendJson(409, "{\"error\":\"Piny jsou obsazené jiným prvkem.\"}");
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
  if (n < 0) doc["error"] = "Neplatné piny.";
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
      sendJson(409, "{\"error\":\"Deska není připojená k internetu (Wi-Fi).\"}");
      return;
    }
    bool ok = notifySendNow(b, "Zkušební zpráva z ESP OS — funguje to! 🎉");
    sendJson(ok ? 200 : 400, ok ? "{\"ok\":true}" : "{\"error\":\"Chybí téma / chat id / token.\"}");
    return;
  }
  sendJson(404, "{\"error\":\"Neznámá karta.\"}");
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
  sendJson(200, "{\"ok\":true}");
  delay(200);
  datalogFlushAll();
  ESP.restart();
}

static void handleOtaDone() {
  bool ok = !Update.hasError();
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false}");
  if (ok) {
    delay(250);
    datalogFlushAll();
    ESP.restart();
  }
}

static void handleOtaUpload() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    Serial.println("OTA zacatek");
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
    delay(0);
  } else if (up.status == UPLOAD_FILE_END) {
    if (!Update.end(true)) Update.printError(Serial);
    else Serial.println("OTA hotovo");
  }
}

void webBegin() {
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
  server.on("/api/config", HTTP_GET, handleConfigGet);
  server.on("/api/config", HTTP_POST, handleConfigPost);
  server.on("/api/dose-history", HTTP_GET, handleDoseHistory);
  server.on("/api/journal", HTTP_GET, handleJournal);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/log", HTTP_GET, handleLog);
  server.on("/api/log.csv", HTTP_GET, handleLogCsv);
  server.on("/api/log-clear", HTTP_POST, handleLogClear);
  server.on("/api/fs", HTTP_GET, handleFs);
  server.on("/api/state", HTTP_GET, handleState);
  server.on("/api/time", HTTP_POST, handleTime);
  server.on("/api/wifi", HTTP_POST, handleWifi);
  server.on("/api/pwm-sim", HTTP_POST, handlePwmSim);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/api/i2c-scan", HTTP_GET, handleI2cScan);
  server.on("/api/notify-test", HTTP_POST, handleNotifyTest);
  server.on("/api/cmd", HTTP_POST, handleCmd);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/ota", HTTP_POST, handleOtaDone, handleOtaUpload);
  const char *captive[] = {"/generate_204", "/gen_204", "/hotspot-detect.html", "/connecttest.txt", "/ncsi.txt", "/fwlink"};
  for (const char *path : captive) server.on(path, HTTP_ANY, redirectPortal);
  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) {
      sendOptions();
      return;
    }
    if (server.uri().startsWith("/api")) {
      sendJson(404, "{\"ok\":false,\"error\":\"Nenalezeno.\"}");
      return;
    }
    redirectHome();
  });
  server.begin();
}

void webLoop() {
  server.handleClient();
  dnsServer.processNextRequest();
}
