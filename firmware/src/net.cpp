#include "net.h"

#include <ESPmDNS.h>
#include <WiFi.h>
#include <time.h>

#include "config.h"

static String apName;
static bool ntpStarted = false;
static uint32_t lastTry = 0;
static uint32_t ntpAt = 0;
static bool announced = false;

const String &netApName() { return apName; }

bool netConnected() { return WiFi.status() == WL_CONNECTED; }

String netStaIp() {
  if (!netConnected()) return "";
  return WiFi.localIP().toString();
}

void netConnectSta() {
  ntpStarted = false;
  announced = false;
  if (gCfg.ssid.length() == 0) {
    WiFi.disconnect(false);
    return;
  }
  WiFi.begin(gCfg.ssid.c_str(), gCfg.pass.c_str());
  lastTry = millis();
}

void netBegin() {
  WiFi.persistent(false);
  WiFi.setSleep(false);
  WiFi.mode(WIFI_AP_STA);
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[20];
  snprintf(name, sizeof(name), "ESP-OS-%02X%02X", mac[4], mac[5]);
  apName = name;
  WiFi.setHostname("esp-os");
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(apName.c_str());
  if (MDNS.begin("esp-os")) MDNS.addService("http", "tcp", 80);
  if (gCfg.ssid.length()) netConnectSta();
}

void netLoop() {
  if (netConnected()) {
    if (!announced) {
      announced = true;
      Serial.print("sit ");
      Serial.println(WiFi.localIP());
    }
    if (!ntpStarted || time(nullptr) < 1700000000) {
      if (!ntpStarted || millis() - ntpAt > 30000) {
        configTzTime("CET-1CEST,M3.5.0/2,M10.5.0/3", "pool.ntp.org", "time.nist.gov");
        ntpStarted = true;
        ntpAt = millis();
        Serial.println("NTP");
      }
    }
    return;
  }
  announced = false;
  if (gCfg.ssid.length() && millis() - lastTry > 20000) {
    lastTry = millis();
    WiFi.begin(gCfg.ssid.c_str(), gCfg.pass.c_str());
  }
}
