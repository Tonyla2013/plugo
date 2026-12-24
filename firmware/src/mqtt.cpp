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
    case Kind::DigitalSchedule:
    case Kind::Doser:
      return "switch";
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

static void publishDiscovery() {
  if (!mqtt.connected()) return;
  for (auto &b : gCfg.blocks) {
    const char *comp = haComponent(b.kind);
    if (!comp) continue;
    String uid = topic("ha/" + b.id);
    JsonDocument doc;
    doc["name"] = b.name;
    doc["unique_id"] = uid;
    doc["state_topic"] = topic("state/" + b.id);
    if (!strcmp(comp, "switch")) {
      doc["command_topic"] = topic("set/" + b.id);
      doc["payload_on"] = "ON";
      doc["payload_off"] = "OFF";
      doc["device_class"] = "switch";
    } else if (!strcmp(comp, "light")) {
      doc["command_topic"] = topic("set/" + b.id);
      doc["brightness_state_topic"] = topic("state/" + b.id);
      doc["brightness_command_topic"] = topic("set/" + b.id);
    } else if (!strcmp(comp, "sensor")) {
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
    JsonObject dev = doc["device"].to<JsonObject>();
    dev["identifiers"][0] = topic("device");
    dev["name"] = "ESP OS";
    dev["sw_version"] = ESP_OS_VERSION;
    dev["model"] = boardChipName();
    dev["manufacturer"] = "ESP OS";
    String t = String("homeassistant/") + comp + "/" + uid + "/config";
    String payload;
    serializeJson(doc, payload);
    mqtt.publish(t.c_str(), payload.c_str(), true);
  }
  discoverySent = true;
}

static void publishStates() {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  JsonObject blocks = doc.to<JsonObject>();
  engineWriteState(blocks);
  for (JsonPair kv : blocks) {
    String id = kv.key().c_str();
    JsonObject st = kv.value().to<JsonObject>();
    String msg;
    const Block *b = nullptr;
    for (auto &blk : gCfg.blocks) if (blk.id == id) b = &blk;
    if (!b) continue;
    if (b->kind == Kind::DigitalOut || b->kind == Kind::DigitalSchedule || b->kind == Kind::Doser) {
      msg = st["output"] | false ? "ON" : "OFF";
    } else if (b->kind == Kind::PwmCurve || b->kind == Kind::PwmMap) {
      msg = String((int)(float(st["out"] | 0)));
    } else if (b->kind == Kind::Temperature || b->kind == Kind::Sensor) {
      if (st["valid"] | false) msg = String(st["temp"].as<float>(), 1);
      else msg = "unavailable";
    } else continue;
    mqtt.publish(topic("state/" + id).c_str(), msg.c_str(), true);
  }
}

static void onMessage(char *topic, byte *payload, unsigned int len) {
  String t = String(topic);
  String val;
  for (unsigned i = 0; i < len; i++) val += (char)payload[i];
  int slash = t.lastIndexOf('/');
  if (slash < 0) return;
  String id = t.substring(slash + 1);
  for (auto &b : gCfg.blocks) {
    if (b.id != id) continue;
    if (b.kind == Kind::DigitalOut) {
      b.on = val == "ON";
      requestSave();
    } else if (b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap) {
      b.manualValue = val.toFloat();
      b.manual = true;
      requestSave();
    }
    break;
  }
}

void mqttBegin() {
  mqtt.setCallback(onMessage);
  mqttOnConfig();
}

void mqttOnConfig() {
  discoverySent = false;
  if (!gCfg.mqttEnabled || !gCfg.mqttHost.length()) return;
  mqtt.setServer(gCfg.mqttHost.c_str(), gCfg.mqttPort > 0 ? gCfg.mqttPort : 1883);
}

void mqttLoop() {
  if (!gCfg.mqttEnabled || !gCfg.mqttHost.length()) return;
  if (!netConnected()) return;
  if (!mqtt.connected()) {
    String clientId = topic("bridge");
    bool ok = gCfg.mqttUser.length()
                  ? mqtt.connect(clientId.c_str(), gCfg.mqttUser.c_str(), gCfg.mqttPass.c_str())
                  : mqtt.connect(clientId.c_str());
    if (ok) {
      Serial.println("MQTT OK");
      publishDiscovery();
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