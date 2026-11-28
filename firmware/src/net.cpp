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

static bool parseIpv4(const String &text, IPAddress &out) {
  int a = 0, b = 0, c = 0, d = 0;
  if (sscanf(text.c_str(), "%d.%d.%d.%d", &a, &b, &c, &d) != 4) return false;
  if (a < 0 || a > 255 || b < 0 || b > 255 || c < 0 || c > 255 || d < 0 || d > 255) return false;
  out = IPAddress((uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d);
  return true;
}

static void applyStaAddress() {
  if (!gCfg.wifiStatic || !gCfg.wifiIp.length()) {
    WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));
    return;
  }
  IPAddress ip, gw, mask, dns;
  if (!parseIpv4(gCfg.wifiIp, ip)) {
    Serial.println("[wifi] neplatna pevna IP, DHCP");
    WiFi.config(IPAddress((uint32_t)0), IPAddress((uint32_t)0), IPAddress((uint32_t)0));
    return;
  }
  // Bez gateway/DNS se dříve brala vlastní IP → žádný internet / NTP.
  // Fallback: x.x.x.1 jako router a DNS (běžný domácí default).
  IPAddress guessGw(ip[0], ip[1], ip[2], 1);
  if (gCfg.wifiGateway.length()) {
    if (!parseIpv4(gCfg.wifiGateway, gw)) gw = guessGw;
  } else {
    gw = guessGw;
    Serial.printf("[wifi] gateway prazdna → %u.%u.%u.%u\n", gw[0], gw[1], gw[2], gw[3]);
  }
  if (!parseIpv4(gCfg.wifiMask.length() ? gCfg.wifiMask : String("255.255.255.0"), mask)) {
    mask = IPAddress(255, 255, 255, 0);
  }
  if (gCfg.wifiDns.length()) {
    if (!parseIpv4(gCfg.wifiDns, dns)) dns = gw;
  } else {
    dns = gw;
    Serial.printf("[wifi] dns prazdne → gateway %u.%u.%u.%u\n", dns[0], dns[1], dns[2], dns[3]);
  }
  if (!WiFi.config(ip, gw, mask, dns)) Serial.println("[wifi] WiFi.config selhalo");
  else Serial.printf("[wifi] pevna %s gw=%u.%u.%u.%u dns=%u.%u.%u.%u\n",
                     gCfg.wifiIp.c_str(), gw[0], gw[1], gw[2], gw[3], dns[0], dns[1], dns[2], dns[3]);
}

void netConnectSta() {
  ntpStarted = false;
  announced = false;
  if (gCfg.ssid.length() == 0) {
    WiFi.disconnect(false);
    return;
  }
  // AP_STA až při připojení k domácí síti — čisté WIFI_AP je stabilnější pro telefon.
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str(), nullptr, 6, 0, 4);
  applyStaAddress();
  WiFi.begin(gCfg.ssid.c_str(), gCfg.pass.c_str());
  lastTry = millis();
  Serial.printf("[wifi] STA begin %s\n", gCfg.ssid.c_str());
}

void netBegin() {
  WiFi.persistent(false);
  WiFi.setSleep(false);
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char name[20];
  snprintf(name, sizeof(name), "ESP-OS-%02X%02X", mac[4], mac[5]);
  apName = name;
  WiFi.setHostname("esp-os");
  // Nejdřív jen AP (bez STA/scan) — telefony se jinak často odmítnou asociovat.
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  bool apOk = WiFi.softAP(apName.c_str(), nullptr, 6, 0, 4);
  Serial.printf("[wifi] AP %s %s ip=%s\n", apName.c_str(), apOk ? "OK" : "FAIL", WiFi.softAPIP().toString().c_str());
  if (MDNS.begin("esp-os")) MDNS.addService("http", "tcp", 80);
  if (gCfg.ssid.length()) {
    delay(300);
    netConnectSta();
  }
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
  if (gCfg.ssid.length() && millis() - lastTry > 30000) {
    lastTry = millis();
    applyStaAddress();
    WiFi.begin(gCfg.ssid.c_str(), gCfg.pass.c_str());
  }
}
