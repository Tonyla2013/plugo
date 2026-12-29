#include "mqtt.h"

#include <PubSubClient.h>
#include <WiFi.h>

#include <ArduinoJson.h>

#include "app.h"
#include "board.h"
#include "config.h"
#include "engine.h"
#include "net.h"
#include "sensors.h"
#include "web.h"

static WiFiClient wifiClient;
static PubSubClient mqtt(wifiClient);
static uint32_t lastPub = 0;
static bool discoverySent = false;

static String topic(const String &suffix) {
  String p = gCfg.mqttPrefix.length() ? gCfg.mqttPrefix : String("esp_os");
  p += "/";
  p += suffix;
  return p;
}

static const char *haComponent(Kind k) {
  switch (k) {
    case Kind::DigitalOut:
      return "switch";
    case Kind::DigitalSchedule:
    case Kind::Doser:
      return "binary_sensor";  // řídí je rozvrh / automatika — z HA jen stav
    case Kind::PwmCurve:
    case Kind::PwmMap:
      return "light";
    case Kind::Thermostat:
      return "climate";
    case Kind::Temperature:
    case Kind::Sensor:
      return "sensor";
    default:
      return nullptr;
  }
}

static void addDevice(JsonDocument &doc) {
  JsonObject dev = doc["device"].to<JsonObject>();
  dev["identifiers"][0] = topic("device");
  dev["name"] = "Plugo";
  dev["sw_version"] = ESP_OS_VERSION;
  dev["model"] = boardChipName();
  dev["manufacturer"] = "Plugo";
}

static void publishDiscovery() {
  if (!mqtt.connected()) return;
  for (auto &b : gCfg.blocks) {
    const char *comp = haComponent(b.kind);
    if (!comp) continue;
    String uid = topic("ha/" + b.id);
    JsonDocument doc;
    doc["name"] = b.name;
    doc["unique_id"] = uid;
    if (!strcmp(comp, "switch")) {
      doc["state_topic"] = topic("state/" + b.id);
      doc["command_topic"] = topic("set/" + b.id);
      doc["payload_on"] = "ON";
      doc["payload_off"] = "OFF";
      doc["device_class"] = "switch";
    } else if (!strcmp(comp, "binary_sensor")) {
      doc["state_topic"] = topic("state/" + b.id);
      doc["payload_on"] = "ON";
      doc["payload_off"] = "OFF";
    } else if (!strcmp(comp, "light")) {
      // zapnout/vypnout a jas (0–100 %) jsou dvě různá témata — dřív HA posílal „ON“ tam, kde deska čekala číslo
      doc["state_topic"] = topic("state/" + b.id);
      doc["command_topic"] = topic("set/" + b.id);
      doc["brightness_state_topic"] = topic("state/" + b.id + "/bri");
      doc["brightness_command_topic"] = topic("set/" + b.id + "/bri");
      doc["brightness_scale"] = 100;
      doc["on_command_type"] = "brightness";
    } else if (!strcmp(comp, "climate")) {
      const char *m = b.mode == "cool" ? "cool" : "heat";
      doc["current_temperature_topic"] = topic("state/" + b.id + "/temp");
      doc["temperature_state_topic"] = topic("state/" + b.id + "/target");
      doc["temperature_command_topic"] = topic("set/" + b.id + "/target");
      doc["action_topic"] = topic("state/" + b.id + "/action");
      doc["modes"][0] = m;
      doc["mode_state_topic"] = topic("state/" + b.id + "/mode");
      float lo = b.tmin < b.tmax ? b.tmin : b.tmax, hi = b.tmin < b.tmax ? b.tmax : b.tmin;
      if (hi > lo) {
        doc["min_temp"] = lo;
        doc["max_temp"] = hi;
      }
      doc["temp_step"] = 0.5;
      doc["temperature_unit"] = "C";
    } else if (!strcmp(comp, "sensor")) {
      doc["state_topic"] = topic("state/" + b.id);
      if (b.kind == Kind::Sensor) {
        String u = sensorUnit(b);
        if (u == "C") u = "°C";
        else if (u == "umol") u = "µmol/m²/s";
        else if (u == "l/min") u = "L/min";
        if (u.length()) doc["unit_of_measurement"] = u;
        if (b.metric == "hum") doc["device_class"] = "humidity";
        else if (u == "°C") doc["device_class"] = "temperature";
        else if (b.metric == "press") doc["device_class"] = "pressure";
        else if (b.metric == "batt") doc["device_class"] = "battery";
        else if (b.source == "scd40") doc["device_class"] = "carbon_dioxide";
      } else {
        doc["unit_of_measurement"] = b.metric == "hum" ? "%" : "°C";
      }
    }
    addDevice(doc);
    String t = String("homeassistant/") + comp + "/" + uid + "/config";
    String payload;
    serializeJson(doc, payload);
    if (!mqtt.publish(t.c_str(), payload.c_str(), true)) Serial.printf("MQTT: discovery %s se neposlal\n", b.id.c_str());
  }
  discoverySent = true;
}

static void pub(const String &suffix, const String &msg) { mqtt.publish(topic(suffix).c_str(), msg.c_str(), true); }

static void publishStates() {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  JsonObject blocks = doc.to<JsonObject>();
  engineWriteState(blocks);
  for (JsonPair kv : blocks) {
    String id = kv.key().c_str();
    JsonObject st = kv.value().as<JsonObject>();  // as, ne to — to<> stav smazalo a HA vždy viděl „vypnuto“
    const Block *b = nullptr;
    for (auto &blk : gCfg.blocks) if (blk.id == id) b = &blk;
    if (!b) continue;
    if (b->kind == Kind::DigitalOut || b->kind == Kind::DigitalSchedule || b->kind == Kind::Doser) {
      pub("state/" + id, (st["output"] | false) ? "ON" : "OFF");
    } else if (b->kind == Kind::PwmCurve || b->kind == Kind::PwmMap) {
      float out = st["out"] | 0.0f;
      pub("state/" + id, out > 0.05f ? "ON" : "OFF");
      pub("state/" + id + "/bri", String((int)roundf(out)));
    } else if (b->kind == Kind::Temperature || b->kind == Kind::Sensor) {
      pub("state/" + id, (st["valid"] | false) ? String(st["temp"].as<float>(), 1) : String("unavailable"));
    } else if (b->kind == Kind::Thermostat) {
      bool cool = b->mode == "cool";
      if (st["valid"] | false) pub("state/" + id + "/temp", String(st["temp"].as<float>(), 1));
      pub("state/" + id + "/target", String(b->target, 1));
      pub("state/" + id + "/mode", cool ? "cool" : "heat");
      pub("state/" + id + "/action", (st["output"] | false) ? (cool ? "cooling" : "heating") : "idle");
    }
  }
}

static void onMessage(char *topicName, byte *payload, unsigned int len) {
  String t = String(topicName);
  String val;
  for (unsigned i = 0; i < len && i < 32; i++) val += (char)payload[i];
  val.trim();
  String base = topic("set/");
  if (!t.startsWith(base)) return;
  String rest = t.substring(base.length());  // „id“ nebo „id/bri“, „id/target“
  String id = rest, sub;
  int slash = rest.indexOf('/');
  if (slash >= 0) {
    id = rest.substring(0, slash);
    sub = rest.substring(slash + 1);
  }
  for (auto &b : gCfg.blocks) {
    if (b.id != id) continue;
    if (b.kind == Kind::DigitalOut && sub.isEmpty()) {
      b.on = val.equalsIgnoreCase("ON");
      requestSave();
    } else if ((b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap)) {
      if (sub == "bri") {
        float bri = val.toFloat();
        if (!isfinite(bri)) return;
        b.manualValue = constrain(bri, 0.0f, 100.0f);
      } else if (val.equalsIgnoreCase("OFF")) {
        b.manualValue = 0;
      } else if (val.equalsIgnoreCase("ON")) {
        if (b.manualValue < 1) b.manualValue = 100;
      } else return;
      b.manual = true;
      requestSave();
    } else if (b.kind == Kind::Thermostat && sub == "target") {
      float v = val.toFloat();
      if (!isfinite(v) || v < -40 || v > 150) return;
      float lo = b.tmin < b.tmax ? b.tmin : b.tmax, hi = b.tmin < b.tmax ? b.tmax : b.tmin;
      if (hi > lo) v = constrain(v, lo, hi);
      b.target = v;
      requestSave();
      lastPub = 0;  // nový cíl hned zpět do HA
    }
    break;
  }
}

void mqttBegin() {
  mqtt.setCallback(onMessage);
  mqtt.setBufferSize(1024);  // výchozích 256 B nestačí na zprávy pro Home Assistant (discovery)
  mqttOnConfig();
}

static volatile bool connecting = false;
static bool cfgPending = false;
static String serverHost;  // PubSubClient si drží jen ukazatel — kopie nesmí zmizet s přepsaným gCfg

/* Překlad jména serveru (DNS) v samostatné úloze: lwip getaddrinfo umí čekat desítky sekund
   a v hlavní smyčce by zastavil automatiku (a mohl spustit watchdog). */
static volatile int dnsState = 0;  // 0 = nic, 1 = běží, 2 = hotovo OK, 3 = chyba
static IPAddress dnsIp;
static char dnsName[96];
static void dnsTask(void *) {
  IPAddress ip;
  bool ok = WiFi.hostByName(dnsName, ip) == 1;
  dnsIp = ip;
  dnsState = ok ? 2 : 3;
  vTaskDelete(nullptr);
}

void mqttOnConfig() {
  if (connecting) { cfgPending = true; return; }  // právě se připojuje (bez zámku) — použije se potom
  discoverySent = false;
  // jiný server, účet nebo předpona témat → odpojit, ať se znovu přihlásí a odebírá správná témata
  static String prev;
  String now = String(gCfg.mqttEnabled) + gCfg.mqttHost + ":" + gCfg.mqttPort + gCfg.mqttUser + gCfg.mqttPass + gCfg.mqttPrefix;
  if (prev.length() && now != prev && mqtt.connected()) mqtt.disconnect();
  prev = now;
  if (!gCfg.mqttEnabled || !gCfg.mqttHost.length()) return;
  serverHost = gCfg.mqttHost;
  mqtt.setServer(serverHost.c_str(), gCfg.mqttPort > 0 ? gCfg.mqttPort : 1883);
}

void mqttLoop() {
  if (!gCfg.mqttEnabled || !gCfg.mqttHost.length()) return;
  if (!netConnected()) return;
  if (!mqtt.connected()) {
    // nepokoušet se při každém průchodu — connect() čeká na odpověď a brzdil by web i automatiku
    static uint32_t lastTry = 0, waitMs = 10000;
    if (lastTry && millis() - lastTry < waitMs) return;
    IPAddress direct;
    if (!direct.fromString(serverHost)) {
      if (dnsState == 1) return;  // překlad ještě běží — automatika jede dál
      if (dnsState == 0) {
        strncpy(dnsName, serverHost.c_str(), sizeof(dnsName) - 1);
        dnsName[sizeof(dnsName) - 1] = 0;
        dnsState = 1;
        if (xTaskCreate(dnsTask, "mqttdns", 4096, nullptr, 1, nullptr) != pdPASS) dnsState = 3;
        return;
      }
      bool resolved = dnsState == 2;
      dnsState = 0;
      if (serverHost != dnsName) return;  // mezitím jiný server — přeložit znovu
      if (!resolved) { lastTry = millis(); waitMs = waitMs < 60000 ? waitMs * 2 : 60000; return; }
      mqtt.setServer(dnsIp, gCfg.mqttPort > 0 ? gCfg.mqttPort : 1883);
    }
    String clientId = topic("bridge");
    String user = gCfg.mqttUser, pass = gCfg.mqttPass;
    mqtt.setSocketTimeout(4);
    wifiClient.setTimeout(4000);
    // Připojení (DNS, TCP) může trvat i desítky sekund u nedostupného serveru — zámek stavu se
    // mezitím pustí, ať web i automatika běží dál (a jde MQTT vypnout).
    connecting = true;
    stateUnlock();
    bool ok = user.length() ? mqtt.connect(clientId.c_str(), user.c_str(), pass.c_str()) : mqtt.connect(clientId.c_str());
    stateLock();
    connecting = false;
    lastTry = millis();
    waitMs = ok ? 10000 : (waitMs < 60000 ? waitMs * 2 : 60000);  // nedostupný server: zkoušet čím dál řidčeji
    if (cfgPending) {
      // nastavení se během připojování změnilo: odpojit a hned zkusit nový server (bez čekání backoffu)
      cfgPending = false;
      if (mqtt.connected()) mqtt.disconnect();
      mqttOnConfig();
      waitMs = 10000;
      lastTry = 0;
      return;
    }
    if (ok && mqtt.connected()) {
      Serial.println("MQTT OK");
      mqtt.subscribe(topic("set/#").c_str());  // bez odběru příkazy z HA nikdy nedorazily
      publishDiscovery();
      lastPub = 0;
    }
    return;
  }
  mqtt.loop();
  uint32_t now = millis();
  if (!discoverySent) publishDiscovery();
  if (now - lastPub >= 5000) {
    lastPub = now;
    publishStates();
  }
}