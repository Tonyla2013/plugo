#include "expander.h"

#include <Wire.h>
#include <vector>

struct ExpBind {
  String id;
  uint8_t addr;
  int sda;
  int scl;
  bool is8575;
  uint16_t mask;
  uint16_t shadow;
};

static std::vector<ExpBind> binds;
static int busSda = -1;
static int busScl = -1;

static const Block *findExpander(const String &id) {
  if (!id.length()) return nullptr;
  for (auto &b : gCfg.blocks) {
    if (b.id == id && b.kind == Kind::I2cExpander) return &b;
  }
  return nullptr;
}

static uint8_t i2cAddr(const Block &b) {
  int a = (int)b.offset;
  if (a < 0x03 || a > 0x77) a = 0x20;
  return (uint8_t)a;
}

static void ensureWire(int sda, int scl) {
  if (sda < 0 || scl < 0) return;
  if (busSda != sda || busScl != scl) {
    Wire.begin(sda, scl);  // už běžící sběrnici nechá být (i pomalejší takt kvůli BH1750); nová = 100 kHz
    busSda = sda;
    busScl = scl;
  }
}

static ExpBind *bindOf(const String &id) {
  for (auto &e : binds) if (e.id == id) return &e;
  return nullptr;
}

void expanderRebind() {
  binds.clear();
  busSda = busScl = -1;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::I2cExpander) continue;
    ExpBind e;
    e.id = b.id;
    e.addr = i2cAddr(b);
    e.sda = b.pin;
    e.scl = b.pin2;
    e.is8575 = b.source == "pcf8575";
    e.mask = e.is8575 ? 0xFFFF : 0x00FF;
    e.shadow = e.mask;
    binds.push_back(e);
    ensureWire(e.sda, e.scl);
    Wire.beginTransmission(e.addr);
    if (e.is8575) {
      Wire.write((uint8_t)(e.shadow & 0xFF));
      Wire.write((uint8_t)((e.shadow >> 8) & 0xFF));
    } else {
      Wire.write((uint8_t)e.shadow);
    }
    Wire.endTransmission();
    Serial.printf("PCF %s 0x%02X\n", e.is8575 ? "8575" : "8574", e.addr);
  }
}

static void flush(ExpBind &e) {
  ensureWire(e.sda, e.scl);
  Wire.beginTransmission(e.addr);
  if (e.is8575) {
    Wire.write((uint8_t)(e.shadow & 0xFF));
    Wire.write((uint8_t)((e.shadow >> 8) & 0xFF));
  } else {
    Wire.write((uint8_t)e.shadow);
  }
  Wire.endTransmission();
}

void expanderWrite(const Block &exp, int channel, bool logicalOn, bool activeLow) {
  ExpBind *e = bindOf(exp.id);
  if (!e || channel < 0) return;
  int maxCh = e->is8575 ? 15 : 7;
  if (channel > maxCh) return;
  uint16_t bit = (uint16_t)(1 << channel);
  // PCF8574/8575 umí proud jen „stáhnout“ (sink): zapnuto = 0 na pinu. Moduly relé a LED na VCC
  // tak svítí/spínají bez přepínače „aktivní v LOW“; ten logiku obrací.
  bool level = logicalOn ^ activeLow;
  if (level) e->shadow &= (uint16_t)~bit;
  else e->shadow |= bit;
  flush(*e);
}

bool expanderRead(const Block &exp, int channel) {
  ExpBind *e = bindOf(exp.id);
  if (!e || channel < 0 || channel > (e->is8575 ? 15 : 7)) return false;
  ensureWire(e->sda, e->scl);
  int need = e->is8575 ? 2 : 1;
  if (Wire.requestFrom((int)e->addr, need) != need) return false;
  uint16_t raw = Wire.read();
  if (e->is8575) raw |= ((uint16_t)Wire.read() << 8);
  // stav výstupů (shadow) se NEpřepisuje přečtenou hodnotou — vstup v LOW by jinak při dalším zápisu
  // zůstal natrvalo výstupem LOW. Vstupy mají v shadow trvale 1 (PCF: 1 = vstup / slabý pull-up).
  bool low = (raw & (1 << channel)) == 0;
  return low;
}