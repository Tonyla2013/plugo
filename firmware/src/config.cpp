#include "config.h"
#include "lang.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <algorithm>

#include "baked_config.h"
#include "board.h"

AppConfig gCfg;
static bool fsOk = false;
static bool savePending = false;
static uint32_t saveAt = 0;

Block::Block()
    : kind(Kind::DigitalOut),
      pinned(true),
      order(0),
      x(-1),
      y(-1),
      w(-1),
      h(-1),
      pin(-1),
      pin2(-1),
      freq(5000),
      invert(false),
      manual(false),
      manualValue(0),
      on(false),
      activeLow(false),
      offset(0),
      metric("value"),
      v4(3.0f),
      v7(2.5f),
      scale(1.0f),
      kh(0),
      target(24),
      hysteresis(0.5f),
      tmin(5),
      tmax(40),
      inMin(22),
      inMax(32),
      outMin(0),
      outMax(100),
      rgbR(64),
      rgbG(128),
      rgbB(255),
      rgbBrightness(100),
      rgbEffect("solid"),
      rgbBlinkMs(500),
      pixelCount(1),
      pixelIndex(0),
      rgbAll(false),
      join("and"),
      channel(-1),
      weekdays(127),
      fadeMs(0),
      fadeStep(0),
      fadeStepMs(0),
      lat(0),
      lon(0),
      daylight(false),
      nCooldown(10),
      pin3(-1),
      pin4(-1),
      angleMin(0),
      angleMax(180),
      rangeDeg(180),
      usMin(500),
      usMax(2500),
      speed(0),
      relax(false),
      travel(20),
      passive(false),
      stepCount(3200),
      accel(1600),
      pulseMs(0),
      autoOffSec(0),
      logEvery(0),
      logKeep(7) {}

const char *kindName(Kind kind) {
  switch (kind) {
    case Kind::PwmCurve: return "pwm_curve";
    case Kind::PwmMap: return "pwm_map";
    case Kind::PwmGroup: return "pwm_group";
    case Kind::BoardRgb: return "board_rgb";
    case Kind::DigitalOut: return "digital_out";
    case Kind::DigitalSchedule: return "digital_schedule";
    case Kind::Temperature: return "temperature";
    case Kind::Thermostat: return "thermostat";
    case Kind::Sensor: return "sensor";
    case Kind::Display: return "display";
    case Kind::Rule: return "rule";
    case Kind::I2cExpander: return "i2c_expander";
    case Kind::Doser: return "doser";
    case Kind::PixelStrip: return "pixel_strip";
    case Kind::Schedule: return "schedule";
    case Kind::BinarySensor: return "binary_sensor";
    case Kind::Ads1115: return "ads1115";
    case Kind::AnalogMux: return "analog_mux";
    case Kind::AnalogChannel: return "analog_channel";
    case Kind::I2cBus: return "i2c_bus";
    case Kind::OneWireBus: return "onewire_bus";
    case Kind::SpiBus: return "spi_bus";
    case Kind::Notify: return "notify";
    case Kind::Servo: return "servo";
    case Kind::Cover: return "cover";
    case Kind::Buzzer: return "buzzer";
    case Kind::Motor: return "motor";
    case Kind::Stepper: return "stepper";
  }
  return "digital_out";
}

static bool kindFrom(const char *name, Kind &kind) {
  if (!name) return false;
  if (!strcmp(name, "pwm_curve")) { kind = Kind::PwmCurve; return true; }
  if (!strcmp(name, "pwm_map")) { kind = Kind::PwmMap; return true; }
  if (!strcmp(name, "pwm_group")) { kind = Kind::PwmGroup; return true; }
  if (!strcmp(name, "board_rgb")) { kind = Kind::BoardRgb; return true; }
  if (!strcmp(name, "digital_out")) { kind = Kind::DigitalOut; return true; }
  if (!strcmp(name, "digital_schedule")) { kind = Kind::DigitalSchedule; return true; }
  if (!strcmp(name, "temperature")) { kind = Kind::Temperature; return true; }
  if (!strcmp(name, "thermostat")) { kind = Kind::Thermostat; return true; }
  if (!strcmp(name, "sensor")) { kind = Kind::Sensor; return true; }
  if (!strcmp(name, "display")) { kind = Kind::Display; return true; }
  if (!strcmp(name, "rule")) { kind = Kind::Rule; return true; }
  if (!strcmp(name, "i2c_expander")) { kind = Kind::I2cExpander; return true; }
  if (!strcmp(name, "doser")) { kind = Kind::Doser; return true; }
  if (!strcmp(name, "pixel_strip")) { kind = Kind::PixelStrip; return true; }
  if (!strcmp(name, "schedule")) { kind = Kind::Schedule; return true; }
  if (!strcmp(name, "binary_sensor")) { kind = Kind::BinarySensor; return true; }
  if (!strcmp(name, "ads1115")) { kind = Kind::Ads1115; return true; }
  if (!strcmp(name, "analog_mux")) { kind = Kind::AnalogMux; return true; }
  if (!strcmp(name, "analog_channel")) { kind = Kind::AnalogChannel; return true; }
  if (!strcmp(name, "i2c_bus")) { kind = Kind::I2cBus; return true; }
  if (!strcmp(name, "onewire_bus")) { kind = Kind::OneWireBus; return true; }
  if (!strcmp(name, "spi_bus")) { kind = Kind::SpiBus; return true; }
  if (!strcmp(name, "notify")) { kind = Kind::Notify; return true; }
  if (!strcmp(name, "servo")) { kind = Kind::Servo; return true; }
  if (!strcmp(name, "cover")) { kind = Kind::Cover; return true; }
  if (!strcmp(name, "buzzer")) { kind = Kind::Buzzer; return true; }
  if (!strcmp(name, "motor")) { kind = Kind::Motor; return true; }
  if (!strcmp(name, "stepper")) { kind = Kind::Stepper; return true; }
  return false;
}

static bool pinOk(int pin) { return boardPinOk(pin); }

/** Smí být pin (1 = pin, 2 = pin2, 3 = pin3, 4 = pin4) jen vstup? Ostatní piny musí umět výstup. */
static bool pinMayBeInputOnly(const Block &b, int which) {
  if (b.kind == Kind::BinarySensor || b.kind == Kind::AnalogMux) return which == 1;
  if (b.kind == Kind::Stepper) return which == 4;
  if (b.kind == Kind::SpiBus) return which == 5;  // MISO je vstup
  if (b.kind == Kind::Sensor) {
    const String &s = b.source;
    if (s == "ph" || s == "tds" || s == "ntc" || s == "soil" || s == "mq" || s == "orp" || s == "ec" || s == "level" || s == "do" || s == "winddir" || s == "flow" || s == "counter") return which == 1;
    if (s == "sound" || s == "pulse" || s == "joystick" || s == "ir") return which == 1;
    if (s == "encoder") return true;
    if (s == "hx711") return which == 1;
    if (s == "pzem" || s == "pms5003" || s == "ld2410" || s == "max31855" || s == "max31865") return which == 1;  // RX / SO
    if (s == "hcsr04") return which == 2;
  }
  return false;
}
static bool needsAnalog(const Block &b) {
  if (b.kind == Kind::AnalogMux) return true;
  if (b.kind != Kind::Sensor) return false;
  const String &s = b.source;
  return s == "ph" || s == "tds" || s == "ntc" || s == "soil" || s == "mq" || s == "orp" || s == "ec" || s == "level" || s == "do" || s == "winddir" ||
         s == "sound" || s == "pulse" || s == "joystick";
}

static float clampRange(float v, float lo, float hi) {
  if (!isfinite(v)) return lo < 0 && hi > 0 ? 0.0f : lo;  // „NaN“/nekonečno z JSONu nesmí projít
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static int readLay(JsonObject item, const char *key, int lo, int hi) {
  if (item[key].isNull()) return -1;
  int value = item[key] | -1;
  if (value < 0) return -1;
  return (int)clampRange(value, lo, hi);
}

static String cleanText(const char *in, size_t maxLen) {
  String out;
  if (!in) return out;
  for (size_t i = 0; in[i] && out.length() < maxLen; i++) {
    unsigned char c = (unsigned char)in[i];
    if (c >= 32) out += (char)c;
  }
  return out;
}

static bool validId(const String &id) {
  if (id.length() < 1 || id.length() > 16) return false;
  for (unsigned i = 0; i < id.length(); i++) {
    char c = id[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

static bool validLook(const String &look) {
  if (look.length() < 1 || look.length() > 16) return false;
  for (unsigned i = 0; i < look.length(); i++) {
    char c = look[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return true;
}

static const char *defaultLook(Kind kind) {
  switch (kind) {
    case Kind::PwmCurve: return "graf";
    case Kind::PwmMap: return "cislo";
    case Kind::PwmGroup: return "kanaly";
    case Kind::BoardRgb: return "swatch";
    case Kind::Temperature: return "cislo";
    case Kind::Thermostat: return "termostat";
    case Kind::Sensor: return "cislo";
    case Kind::Display: return "cislo";
    case Kind::Rule: return "veta";
    case Kind::I2cExpander: return "kompakt";
    case Kind::Doser: return "cislo";
    case Kind::PixelStrip: return "swatch";
    case Kind::Schedule: return "kompakt";
    case Kind::BinarySensor: return "kompakt";
    case Kind::Notify: return "kompakt";
    case Kind::Ads1115: return "kompakt";
    case Kind::AnalogMux: return "kompakt";
    case Kind::AnalogChannel: return "cislo";
    case Kind::I2cBus: return "kompakt";
    case Kind::OneWireBus: return "kompakt";
    case Kind::SpiBus: return "kompakt";
    case Kind::Servo: return "poloha";
    case Kind::Cover: return "okno";
    case Kind::Buzzer: return "kompakt";
    case Kind::Motor: return "vrtule";
    case Kind::Stepper: return "osa";
    default: return "spinac";
  }
}

enum class PinUse : uint8_t { None, Exclusive, SharedDht, I2c };

static bool knownSensor(const char *source) {
  if (!source) return false;
  static const char *ok[] = {"dht11", "dht22", "sht31", "aht10", "htu21", "ds3231", "ph", "tds", "ntc", "bh1750", "veml7700", "vl53l0x", "vl53l1x", "as7341",
                             "bme280", "scd40", "ina219", "soil", "mq", "hx711", "hcsr04", "flow", "encoder", "counter", "ble", "espnow", "sht4x", "orp", "ec", "level", "do", "winddir", "ltr390", "ina226", "pzem", "pms5003", "ld2410", "max31855", "max31865",
                             "sound", "pulse", "joystick", "ir"};
  for (const char *s : ok) if (!strcmp(source, s)) return true;
  return false;
}

// v3: I2C čidla — sdílí SDA/SCL.
bool sensorIsI2c(const String &s) {
  return s == "sht31" || s == "aht10" || s == "htu21" || s == "ds3231" || s == "bh1750" || s == "veml7700" ||
         s == "vl53l0x" || s == "vl53l1x" || s == "as7341" || s == "bme280" || s == "scd40" || s == "ina219" || s == "sht4x" || s == "ina226" || s == "ltr390";
}
// v3: čidla se dvěma vlastními piny (HX711 DT+SCK, HC-SR04 Trig+Echo).
bool sensorIsDistance(const String &s) { return s == "vl53l0x" || s == "vl53l1x" || s == "hcsr04"; }
bool sensorIsDual(const String &s) {
  return s == "hx711" || s == "hcsr04" || s == "encoder" || s == "pzem" || s == "pms5003" || s == "ld2410" || s == "max31855" || s == "max31865";
}
// v3: čidla na jednom vlastním pinu (analog / pulzy).
static bool sensorIsSolo(const String &s) {
  return s == "ph" || s == "tds" || s == "ntc" || s == "soil" || s == "mq" || s == "orp" || s == "ec" || s == "level" || s == "do" || s == "winddir" || s == "flow" || s == "counter" ||
         s == "sound" || s == "pulse" || s == "joystick" || s == "ir" || sensorIsDual(s);
}

static bool usesExpander(const Block &b) {
  return b.expanderId.length() > 0;
}

static PinUse pinUse(const Block &b) {
  if (b.busId.length()) {
    // sběrnice dá jen I2C piny — SPI displej (ST7735) a MAX31855/65 si dál drží vlastní CS/DC piny
    bool spiOwn = (b.kind == Kind::Display && !(b.source == "ssd1306" || b.source == "lcd1602" || b.source == "lcd2004" || b.source.length() == 0)) ||
                  (b.kind == Kind::Sensor && (b.source == "max31855" || b.source == "max31865"));
    if (!spiOwn && (b.kind == Kind::Sensor || b.kind == Kind::Display || b.kind == Kind::Ads1115 || b.kind == Kind::I2cExpander)) {
      return PinUse::None;
    }
  }
  if (b.kind == Kind::Rule || b.kind == Kind::PwmGroup || b.kind == Kind::Schedule || b.kind == Kind::Notify) return PinUse::None;
  if (b.kind == Kind::AnalogChannel) return b.input.length() || b.pin < 0 ? PinUse::None : PinUse::Exclusive;  // bez hubu = přímý GPIO
  if (b.kind == Kind::I2cBus || b.kind == Kind::I2cExpander || b.kind == Kind::Ads1115) return PinUse::I2c;
  if (b.kind == Kind::OneWireBus) return PinUse::Exclusive;
  if (b.kind == Kind::SpiBus) return PinUse::Exclusive;
  if (b.kind == Kind::BinarySensor) return PinUse::Exclusive;
  if (b.kind == Kind::AnalogMux) return PinUse::Exclusive;
  if (b.kind == Kind::PixelStrip) return PinUse::Exclusive;
  if ((b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule || b.kind == Kind::Thermostat || b.kind == Kind::Doser) && usesExpander(b)) {
    return PinUse::None;
  }
  if (b.kind == Kind::BoardRgb) return PinUse::Exclusive;
  // jen OLED a LCD s převodníkem jsou na I2C; TM1637, ST7735 (SPI) a paralelní LCD mají vlastní piny
  if (b.kind == Kind::Display && (b.source == "ssd1306" || b.source == "lcd1602" || b.source == "lcd2004" || b.source.length() == 0)) return PinUse::I2c;
  if (b.kind == Kind::Display) return PinUse::Exclusive;
  if (b.kind == Kind::Temperature) return b.source == "ds18b20" ? PinUse::Exclusive : PinUse::None;
  if (b.kind == Kind::Sensor) {
    if (b.source == "dht11" || b.source == "dht22") return PinUse::SharedDht;
    if (sensorIsI2c(b.source)) return PinUse::I2c;
    if (sensorIsSolo(b.source)) return PinUse::Exclusive;
    return PinUse::None;
  }
  return PinUse::Exclusive;
}

// v3.1: vlastní piny prvku navíc k „pin“ (roleta: DOLŮ).
static int ownExtraPins(const Block &b, int *out) {
  int n = 0;
  if (b.kind == Kind::AnalogMux) {
    const int mp[] = {b.pin2, b.freq, b.fadeMs, b.fadeStep, b.fadeStepMs};
    for (int p : mp) if (p >= 0) out[n++] = p;
    return n;
  }
  if (b.kind == Kind::Cover || b.kind == Kind::Motor || b.kind == Kind::Stepper) out[n++] = b.pin2;
  // displej mimo I2C a sběrnice SPI: druhý pin je vlastní (dřív se nehlídal proti kolizím)
  if ((b.kind == Kind::Display || b.kind == Kind::SpiBus) && pinUse(b) == PinUse::Exclusive && b.pin2 >= 0) out[n++] = b.pin2;
  if (b.kind == Kind::SpiBus) {  // MISO a CS sběrnice taky hlídat (platný pin, kolize)
    if ((int)b.v4 >= 0) out[n++] = (int)b.v4;
    if ((int)b.kh >= 0) out[n++] = (int)b.kh;
  }
  if (b.kind == Kind::Sensor && b.source == "encoder" && b.pin3 >= 0) out[n++] = b.pin3;
  if (b.kind == Kind::Sensor && (b.source == "max31855" || b.source == "max31865")) {
    if (b.pin3 >= 0) out[n++] = b.pin3;
    if (b.source == "max31865" && b.pin4 >= 0) out[n++] = b.pin4;
  }
  if (b.kind == Kind::Stepper) {
    if (b.pin3 >= 0) out[n++] = b.pin3;
    if (b.pin4 >= 0) out[n++] = b.pin4;
  }
  return n;
}

static bool isTempInput(const Block &b) {
  if (b.kind == Kind::Temperature) return true;
  if (b.kind != Kind::Sensor || b.metric == "hum") return false;
  if (b.source == "bme280" || b.source == "scd40" || b.source == "ble" || b.source == "espnow") return b.metric == "temp";
  if (b.source == "sht4x") return b.metric == "temp";
  return b.source == "dht11" || b.source == "dht22" || b.source == "sht31" || b.source == "aht10" || b.source == "htu21" || b.source == "ntc" ||
         b.source == "max31855" || b.source == "max31865";
}

static bool isValueInput(const Block &b) {
  return b.kind == Kind::Temperature || b.kind == Kind::Sensor || b.kind == Kind::AnalogChannel || b.kind == Kind::BinarySensor;
}

static bool knownJoin(const String &join) {
  return join == "and" || join == "or" || join == "xor" || join == "nand" || join == "nor" || join == "not" || join == "rs"
    || join == "interlock" || join == "toggle" || join == "rtrig" || join == "ftrig"
    || join == "ton" || join == "tof" || join == "tp" || join == "cycle" || join == "sched" || join == "astro" || join == "ramp"
    || join == "hyst" || join == "window" || join == "calib" || join == "smooth" || join == "lut"
    || join == "seq" || join == "ctu" || join == "timeout" || join == "failsafe" || join == "hoa" || join == "hours";
}

static bool readConds(JsonVariant list, std::vector<Cond> &out, const String &name, String &err) {
  int count = 0;
  for (JsonObject row : list.as<JsonArray>()) {
    if (count++ >= 8) {
      err = L("„", "“") + name + L("“ má příliš mnoho řádků.", "” has too many rows.");
      return false;
    }
    Cond c;
    c.id = cleanText(row["id"] | "", 16);
    c.op = cleanText(row["op"] | "gt", 8);
    if (c.op != "gt" && c.op != "lt" && c.op != "gte" && c.op != "lte" && c.op != "eq" && c.op != "on" && c.op != "off" && c.op != "lost") c.op = "gt";
    c.value = clampRange(row["value"] | 0.0f, -100000, 100000);  // lux až 65535, časy v s až ~27 h
    c.neg = row["not"] | false;
    if (c.id.length() && !validId(c.id)) {
      err = L("„", "“") + name + L("“ odkazuje na neznámou kartu.", "” refers to an unknown card.");
      return false;
    }
    out.push_back(c);
  }
  return true;
}

static bool readActs(JsonVariant list, std::vector<Act> &out, const String &name, String &err) {
  int count = 0;
  for (JsonObject row : list.as<JsonArray>()) {
    if (count++ >= 8) {
      err = L("„", "“") + name + L("“ má příliš mnoho řádků.", "” has too many rows.");
      return false;
    }
    Act a;
    a.id = cleanText(row["id"] | "", 16);
    a.act = cleanText(row["act"] | "pwm", 8);
    if (a.act != "pwm" && a.act != "on" && a.act != "off" && a.act != "own" && a.act != "rgb" && a.act != "dose") a.act = "pwm";
    // −100…100: záporná = DC motor pozpátku (světla a spínače si hodnotu ořežou samy na 0–100)
    a.value = clampRange(row["value"] | 0.0f, -100, 100);
    a.doseMl = clampRange(row["doseMl"] | (a.value > 0 ? a.value : 0.0f), 0, 5000);  // dřív se četlo před načtením value
    a.rgbR = (int)clampRange(row["r"] | 64.0f, 0, 255);
    a.rgbG = (int)clampRange(row["g"] | 128.0f, 0, 255);
    a.rgbB = (int)clampRange(row["b"] | 255.0f, 0, 255);
    a.rgbAddr = (int)clampRange(row["address"] | 0.0f, 0, 63);
    a.rgbEffect = cleanText(row["rgbEffect"] | "", 12);
    if (a.rgbEffect != "solid" && a.rgbEffect != "blink" && a.rgbEffect != "breathe" && a.rgbEffect != "off") a.rgbEffect = "";
    a.rgbBlinkMs = (int)clampRange(row["rgbBlinkMs"] | 500.0f, 100, 10000);
    a.rgbAll = row["rgbAll"] | false;
    if (a.id.length() && !validId(a.id)) {
      err = L("„", "“") + name + L("“ odkazuje na neznámou kartu.", "” refers to an unknown card.");
      return false;
    }
    out.push_back(a);
  }
  return true;
}

static void addPoint(Block &b, int t, float v) {
  Point p;
  p.t = t;
  p.v = v;
  b.points.push_back(p);
}

static void addWindow(Block &b, int start, int end) {
  Window w;
  w.start = start;
  w.end = end;
  b.windows.push_back(w);
}

void loadDefaults(AppConfig &cfg) {
  cfg = AppConfig();
  cfg.bakeId = "default";
  Block pwm;
  pwm.id = "pwm1";
  pwm.name = L("Denní křivka", "Daily curve");
  pwm.kind = Kind::PwmCurve;
  pwm.appearance = "graf";
  pwm.pin = 4;
  pwm.order = 0;
  addPoint(pwm, 360, 0);
  addPoint(pwm, 720, 100);
  addPoint(pwm, 1080, 100);
  addPoint(pwm, 1260, 0);
  Block temp;
  temp.id = "temp1";
  temp.name = "Teplota";
  temp.kind = Kind::Temperature;
  temp.appearance = "cislo";
  temp.source = "sim";
  temp.pin = -1;
  temp.order = 1;
  Block therm;
  therm.id = "therm1";
  therm.name = "Termostat";
  therm.kind = Kind::Thermostat;
  therm.appearance = "termostat";
  therm.pin = 5;
  therm.input = "temp1";
  therm.mode = "heat";
  therm.order = 2;
  cfg.blocks.push_back(pwm);
  cfg.blocks.push_back(temp);
  cfg.blocks.push_back(therm);
}

static String bakeOf(const String &json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return "";
  if (doc["bakeId"].isNull()) return "";
  return cleanText(doc["bakeId"].as<const char *>(), 40);
}

static bool readFile(String &out) {
  if (!LittleFS.exists("/config.json")) return false;
  File file = LittleFS.open("/config.json", "r");
  if (!file) return false;
  out = file.readString();
  file.close();
  return out.length() > 0;
}

bool parseConfig(const String &json, AppConfig &cfg, String &err) {
  JsonDocument doc;
  DeserializationError derr = deserializeJson(doc, json);
  if (derr) {
    err = L("JSON nejde přečíst.", "Can't read the JSON.");
    return false;
  }
  if (!doc["blocks"].is<JsonArray>()) {
    err = L("Chybí seznam prvků.", "The list of parts is missing.");
    return false;
  }

  AppConfig next;
  next.bakeId = cleanText(doc["bakeId"] | "", 40);
  next.ssid = cleanText(doc["wifi"]["ssid"] | "", 32);
  next.pass = cleanText(doc["wifi"]["password"] | "", 64);
  next.wifiStatic = doc["wifi"]["static"] | false;
  next.wifiIp = cleanText(doc["wifi"]["ip"] | "", 15);
  next.wifiGateway = cleanText(doc["wifi"]["gateway"] | "", 15);
  next.wifiMask = cleanText(doc["wifi"]["mask"] | "", 15);
  next.wifiDns = cleanText(doc["wifi"]["dns"] | "", 15);
  next.apPass = cleanText(doc["wifi"]["apPass"] | "", 63);
  next.pinHash = cleanText(doc["security"]["pinHash"] | "", 100);
  if (next.apPass.length() && next.apPass.length() < 8) next.apPass = "";  // WPA2 chce aspoň 8 znaků
  if (!doc["mqtt"].isNull()) {
    next.mqttEnabled = doc["mqtt"]["enabled"] | false;
    next.mqttHost = cleanText(doc["mqtt"]["host"] | "", 64);
    next.mqttPort = doc["mqtt"]["port"] | 1883;
    if (next.mqttPort < 1 || next.mqttPort > 65535) next.mqttPort = 1883;
    next.mqttUser = cleanText(doc["mqtt"]["user"] | "", 32);
    next.mqttPass = cleanText(doc["mqtt"]["password"] | "", 64);
    next.mqttPrefix = cleanText(doc["mqtt"]["prefix"] | "esp_os", 32);
  }
  {
    String st = doc["storage"] | "";
    next.storage = st == "noota" || st == "ble" ? st : String();  // „ble“ se dřív ztrácelo
  }
  next.espnowShare = false;
  next.feedMin = (int)clampRange(doc["feedMin"] | 10.0f, 1, 120);
  {
    String tz = cleanText(doc["tz"] | "", 48);
    bool good = tz.length() > 0;
    for (size_t i = 0; i < tz.length() && good; i++) good = isalnum((unsigned char)tz[i]) || strchr("<>+-,./:", tz[i]);
    next.tz = good ? tz : String();
  }
  next.reminders.clear();
  if (doc["reminders"].is<JsonArray>()) {
    for (JsonObject r : doc["reminders"].as<JsonArray>()) {
      if (next.reminders.size() >= 20) break;
      Reminder m;
      m.id = cleanText(r["id"] | "", 12);
      m.text = cleanText(r["text"] | "", 60);
      m.days = (int)clampRange(r["days"] | 30.0f, 1, 3650);
      m.last = cleanText(r["last"] | "", 10);
      if (m.text.length()) next.reminders.push_back(m);
    }
  }
  next.espnowName = "";
  next.espnowGroup = "";
  if (!doc["espnow"].isNull()) {
    next.espnowShare = doc["espnow"]["share"] | false;
    next.espnowName = cleanText(doc["espnow"]["name"] | "", 23);
    next.espnowGroup = cleanText(doc["espnow"]["group"] | "", 24);
  }

  int index = 0;
  // rovnou celá kapacita — postupné zvětšování vektoru potřebuje na chvíli starý i nový blok RAM najednou
  if (doc["blocks"].as<JsonArray>().size() > 32) {  // dřív se nejdřív alokovalo — 600 prázdných {} = restart
    err = L("Nejvýše 32 prvků.", "At most 32 parts.");
    return false;
  }
  next.blocks.reserve(doc["blocks"].as<JsonArray>().size());
  for (JsonObject item : doc["blocks"].as<JsonArray>()) {
    if (next.blocks.size() >= 32) {
      err = L("Nejvýše 32 prvků.", "At most 32 parts.");
      return false;
    }
    if (item.isNull()) {
      err = L("Prvek nejde přečíst.", "Can't read a part.");
      return false;
    }
    Block b;
    b.id = cleanText(item["id"] | "", 16);
    if (!validId(b.id)) {
      err = L("Neplatný identifikátor prvku.", "Invalid part identifier.");
      return false;
    }
    for (auto &have : next.blocks) {
      if (have.id == b.id) {
        err = L("Duplicitní prvek.", "Duplicate part.");
        return false;
      }
    }
    const char *kname = item["kind"] | "";
    if (!kindFrom(kname, b.kind)) {
      err = L("Neznámý typ prvku.", "Unknown part type.");
      return false;
    }
    b.name = cleanText(item["name"] | "", 48);
    if (b.name.length() == 0) {
      err = L("Prvek nemá název.", "A part has no name.");
      return false;
    }
    String look = cleanText(item["appearance"] | "", 16);
    b.appearance = validLook(look) ? look : defaultLook(b.kind);
    b.pinned = item["pinned"] | true;
    b.bootOff = item["bootOff"] | false;
    b.feedPause = item["feedPause"] | false;
    b.calAt = cleanText(item["calAt"] | "", 10);
    b.dayMaxMin = (int)clampRange(item["dayMaxMin"] | 0.0f, 0, 1440);
    b.order = item["order"] | index;
    b.x = readLay(item, "x", 0, 3000);
    b.y = readLay(item, "y", 0, 4000);
    b.w = readLay(item, "w", 160, 1200);
    b.h = readLay(item, "h", 140, 900);
    b.freq = item["freq"] | 5000;
    if (b.freq < 100 || b.freq > 20000) b.freq = 5000;
    b.invert = item["invert"] | false;
    b.manual = item["manual"] | false;
    b.manualValue = clampRange(item["manualValue"] | 0.0f, 0, 100);
    b.on = item["on"] | false;
    b.activeLow = item["activeLow"] | false;
    // Binární vstup: UI posílá „invert“, starší firmware ukládal „activeLow“. Platí „invert“, když je.
    if (b.kind == Kind::BinarySensor && !item["invert"].isNull()) b.activeLow = item["invert"] | false;
    b.offset = clampRange(item["offset"] | 0.0f, -50, 50);
    b.input = cleanText(item["input"] | "", 16);
    if (b.kind == Kind::Thermostat) {
      b.mode = (strcmp(item["mode"] | "heat", "cool") == 0) ? "cool" : "heat";
    } else if (b.kind == Kind::PwmGroup) {
      const char *gm = item["mode"] | "scheduled";
      if (!strcmp(gm, "off")) b.mode = "off";
      else if (!strcmp(gm, "manual")) b.mode = "manual";
      else b.mode = "scheduled";
    } else {
      b.mode = "";
    }
    b.target = clampRange(item["target"] | 24.0f, -40, 125);
    b.hysteresis = clampRange(item["hysteresis"] | 0.5f, 0, 30);
    b.tmin = clampRange(item["tmin"] | 5.0f, -40, 125);
    b.tmax = clampRange(item["tmax"] | 40.0f, -40, 125);
    if (b.tmax < b.tmin) {
      float swap = b.tmin;
      b.tmin = b.tmax;
      b.tmax = swap;
    }
    b.inMin = clampRange(item["inMin"] | 22.0f, -100, 5000);
    b.inMax = clampRange(item["inMax"] | 32.0f, -100, 5000);
    b.outMin = clampRange(item["outMin"] | 0.0f, 0, 100);
    b.outMax = clampRange(item["outMax"] | 100.0f, 0, 100);
    const char *source = item["source"] | "";
    if (b.kind == Kind::Temperature) {
      b.source = !strcmp(source, "ds18b20") ? "ds18b20" : "sim";
    } else if (b.kind == Kind::I2cExpander) {
      b.source = !strcmp(source, "pcf8575") ? "pcf8575" : "pcf8574";
      int addr = (int)clampRange(item["offset"] | item["i2cAddr"] | 32.0f, 1, 127);
      b.offset = (float)addr;
    } else if (b.kind == Kind::Display) {
      static const char *disp[] = {"ssd1306", "tm1637", "lcd1602", "lcd2004", "lcd1602_pin", "lcd2004_pin", "st7735"};
      b.source = "ssd1306";
      for (const char *d : disp) if (source && !strcmp(source, d)) { b.source = d; break; }
    } else if (b.kind == Kind::Sensor) {
      if (!knownSensor(source)) {
        err = L("Neznámé čidlo u „", "Unknown sensor in “") + b.name + L("“.", "”.");
        return false;
      }
      b.source = source;
    } else if (b.kind == Kind::Notify) {
      const char *svc = item["service"] | "ntfy";
      b.source = !strcmp(svc, "telegram") ? "telegram" : !strcmp(svc, "webhook") ? "webhook" : "ntfy";
      b.nTarget = cleanText(item["target"] | "", 160);
      b.nToken = cleanText(item["token"] | "", 64);
      b.nText = cleanText(item["text"] | "", 160);
      int cd = item["cooldown"] | 10;
      b.nCooldown = cd < 0 ? 0 : (cd > 1440 ? 1440 : cd);
    } else if (b.kind == Kind::BinarySensor) {
      // v3: druh binárního čidla (pir, leak, door…) — jen pro texty v UI.
      b.source = cleanText(source, 12);
    } else {
      b.source = "sim";
    }
    b.place = cleanText(item["place"] | "", 10);
    if (b.kind == Kind::Sensor && b.source == "espnow") {
      // „AA:BB:CC:DD:EE:FF/id“ — MAC velkými písmeny, id karty beze změny
      String rem = cleanText(item["remote"] | "", 34);
      String mac = rem.substring(0, 17);
      mac.toUpperCase();
      b.remote = mac + rem.substring(17);
    }
    if (b.kind == Kind::Sensor && b.source == "ble") {
      b.bleAddr = cleanText(item["bleAddr"] | "", 17);
      b.bleAddr.toUpperCase();
    }
    const char *metric = item["metric"] | "";
    if (!strcmp(metric, "hum")) b.metric = "hum";
    else if (!strcmp(metric, "temp")) b.metric = "temp";
    else if (!strcmp(metric, "press")) b.metric = "press";
    else if (!strcmp(metric, "volt")) b.metric = "volt";
    else if (!strcmp(metric, "curr")) b.metric = "curr";
    else if (!strcmp(metric, "power")) b.metric = "power";
    else if (!strcmp(metric, "total")) b.metric = "total";
    else if (!strcmp(metric, "min")) b.metric = "min";
    else if (!strcmp(metric, "hour")) b.metric = "hour";
    else if (!strcmp(metric, "batt")) b.metric = "batt";
    else if (!strcmp(metric, "sal")) b.metric = "sal";
    else if (!strcmp(metric, "ms")) b.metric = "ms";
    else if (!strcmp(metric, "pct")) b.metric = "pct";
    else if (!strcmp(metric, "energy")) b.metric = "energy";
    else if (!strcmp(metric, "freq")) b.metric = "freq";
    else if (!strcmp(metric, "pf")) b.metric = "pf";
    else if (!strcmp(metric, "pm1")) b.metric = "pm1";
    else if (!strcmp(metric, "pm10")) b.metric = "pm10";
    else if (!strcmp(metric, "pres")) b.metric = "pres";
    else if (!strcmp(metric, "move")) b.metric = "move";
    else if (b.source == "dht11" || b.source == "dht22" || b.source == "sht31" || b.source == "sht4x" || b.source == "ntc" || b.source == "ble" || b.source == "max31855" || b.source == "max31865") b.metric = "temp";
    else b.metric = "value";
    b.v4 = clampRange(item["v4"] | 3.0f, 0.05f, 3.25f);
    b.v7 = clampRange(item["v7"] | 2.5f, 0.05f, 3.25f);
    if (b.v4 < b.v7) {
      float swap = b.v4;
      b.v4 = b.v7;
      b.v7 = swap;
    }
    b.scale = clampRange(item["scale"] | 1.0f, 0.01f, 20.0f);
    b.kh = clampRange(item["kh"] | 0.0f, 0.0f, 5000.0f);
    if (b.kind == Kind::Sensor && b.source == "hx711") {
      // scale = dílků převodníku na gram, kh = tára (surová hodnota prázdné váhy).
      b.scale = clampRange(item["scale"] | 400.0f, 0.001f, 1000000.0f);
      b.kh = clampRange(item["kh"] | 0.0f, -16777216.0f, 16777216.0f);
      b.offset = clampRange(item["offset"] | 0.0f, -100000, 100000);
    } else if (b.kind == Kind::Sensor && b.source == "flow") {
      b.scale = clampRange(item["scale"] | 450.0f, 1.0f, 100000.0f);  // pulzů na litr
    } else if (b.kind == Kind::Sensor && b.source == "counter") {
      b.scale = clampRange(item["scale"] | 1.0f, 0.001f, 100000.0f);  // pulzů na jednotku
      if (b.metric != "total" && b.metric != "hour") b.metric = "min";
      const char *cm = item["mode"] | "";
      b.mode = !strcmp(cm, "rain") ? "rain" : !strcmp(cm, "wind") ? "wind" : "";
    } else if (b.kind == Kind::Sensor && b.source == "level") {
      // bez prohazování: v7 = prázdná, v4 = plná (snímač může být i obráceně)
      b.v7 = clampRange(item["v7"] | 0.33f, 0.0f, 3.3f);
      b.v4 = clampRange(item["v4"] | 3.0f, 0.0f, 3.3f);
      b.kh = clampRange(item["kh"] | 100.0f, 1, 5000);       // výška plné nádrže v cm
      b.offset = clampRange(item["offset"] | 0.0f, -500, 500);
    } else if (b.kind == Kind::Sensor && b.source == "do") {
      b.v4 = clampRange(item["v4"] | 1.3f, 0.05f, 3.3f);    // napětí na vzduchu
      b.kh = clampRange(item["kh"] | 25.0f, 0, 40);          // teplota při kalibraci
    } else if (b.kind == Kind::Sensor && (b.source == "max31855" || b.source == "max31865")) {
      b.pin3 = item["pin3"] | -1;
      b.pin4 = b.source == "max31865" ? (item["pin4"] | -1) : -1;
      b.offset = clampRange(item["offset"] | 0.0f, -50, 50);
      if (b.source == "max31865") {
        b.kh = clampRange(item["kh"] | 430.0f, 100, 5000);  // referenční odpor (430 = PT100, 4300 = PT1000)
        b.mode = strcmp(item["mode"] | "", "3w") == 0 ? "3w" : "";
      }
    } else if (b.kind == Kind::Sensor && b.source == "winddir") {
      b.offset = clampRange(item["offset"] | 0.0f, -180, 180);  // natočení severu
    } else if (b.kind == Kind::Sensor && b.source == "orp") {
      b.offset = clampRange(item["offset"] | 0.0f, -500, 500);  // kalibrace v mV
    } else if (b.kind == Kind::Sensor && b.source == "encoder") {
      b.inMin = clampRange(item["inMin"] | 0.0f, -100000, 100000);
      b.inMax = clampRange(item["inMax"] | 100.0f, -100000, 100000);
      b.scale = clampRange(item["scale"] | 5.0f, 0.001f, 10000.0f);   // krok na cvaknutí
      b.offset = clampRange(item["offset"] | 0.0f, -100000, 100000);  // hodnota po zapnutí
      b.v4 = clampRange(item["v4"] | 4.0f, 1, 4);                     // impulzů na cvaknutí
      b.pin3 = item["pin3"] | -1;
    } else if (b.kind == Kind::Sensor && sensorIsDistance(b.source)) {
      // kalibrace dálkoměru (shodně s normalizeDistance v shared/logic.mjs):
      // cm = vzdálenost, level = výška nad dnem (inMin − cm), pct = naplnění mezi inMin (0 %) a inMax (100 %)
      const char *dm = item["mode"] | "cm";
      b.mode = !strcmp(dm, "level") ? "level" : !strcmp(dm, "pct") ? "pct" : "cm";
      b.inMin = clampRange(item["inMin"] | 100.0f, 0, 1000);
      b.inMax = clampRange(item["inMax"] | 10.0f, 0, 1000);
    }
    b.expanderId = cleanText(item["expanderId"] | "", 16);
    b.busId = cleanText(item["busId"] | "", 16);
    b.channel = item["channel"] | -1;
    b.weekdays = item["weekdays"] | 127;
    if (b.weekdays < 0 || b.weekdays > 127) b.weekdays = 127;
    if (b.channel < -1 || b.channel > 15) b.channel = -1;
    b.fadeMs = item["fadeMs"] | 0;
    if (b.fadeMs < 0 || b.fadeMs > 600000) b.fadeMs = 0;
    b.fadeStep = item["fadeStep"] | 0;
    if (b.fadeStep < 0 || b.fadeStep > 100) b.fadeStep = 0;
    b.fadeStepMs = item["fadeStepMs"] | 0;
    if (b.fadeStepMs < 0 || b.fadeStepMs > 60000) b.fadeStepMs = 0;
    b.lat = clampRange(item["lat"] | 0.0f, -90.0f, 90.0f);
    b.lon = clampRange(item["lon"] | 0.0f, -180.0f, 180.0f);
    b.daylight = item["daylight"] | false;
    if (item["ux"].is<JsonObject>()) {
      String tmp;
      serializeJson(item["ux"], tmp);
      if (tmp.length() <= 700) b.uxJson = tmp;
    }
    if (!item["layout"].isNull()) {
      String tmp;
      serializeJson(item["layout"], tmp);
      b.layoutJson = tmp;
    }

    if (b.kind == Kind::BoardRgb) {
      b.rgbR = (int)clampRange(item["r"] | (float)b.rgbR, 0, 255);
      b.rgbG = (int)clampRange(item["g"] | (float)b.rgbG, 0, 255);
      b.rgbB = (int)clampRange(item["b"] | (float)b.rgbB, 0, 255);
      b.rgbBrightness = (int)clampRange(item["brightness"] | (float)b.rgbBrightness, 0, 100);
      b.rgbEffect = cleanText(item["rgbEffect"] | "solid", 12);
      if (b.rgbEffect != "blink" && b.rgbEffect != "breathe" && b.rgbEffect != "off") b.rgbEffect = "solid";
      b.rgbBlinkMs = (int)clampRange(item["rgbBlinkMs"] | 500.0f, 100, 10000);
      b.pixelCount = (int)clampRange(item["pixelCount"] | 1.0f, 1, 64);
      b.pixelIndex = (int)clampRange(item["pixelIndex"] | 0.0f, 0, (float)(b.pixelCount - 1));
      b.rgbAll = item["rgbAll"] | false;
      b.manual = true;
    }

    if (b.kind == Kind::PwmCurve) {
      int count = 0;
      for (JsonObject p : item["points"].as<JsonArray>()) {
        if (count++ >= 48) {
          err = L("Příliš mnoho bodů křivky.", "Too many curve points.");
          return false;
        }
        addPoint(b, (int)clampRange(p["t"] | 0, 0, 1439), clampRange(p["v"] | 0.0f, 0, 100));
      }
      std::stable_sort(b.points.begin(), b.points.end(), [](const Point &a, const Point &c) { return a.t < c.t; });
      std::vector<Point> uniq;
      for (auto &p : b.points) {
        if (!uniq.empty() && uniq.back().t == p.t) uniq.back() = p;
        else uniq.push_back(p);
      }
      b.points.swap(uniq);
    }

    if (b.kind == Kind::DigitalSchedule || b.kind == Kind::Schedule) {
      int count = 0;
      for (JsonObject w : item["windows"].as<JsonArray>()) {
        if (count++ >= 24) {
          err = L("Příliš mnoho intervalů.", "Too many intervals.");
          return false;
        }
        addWindow(b, (int)clampRange(w["start"] | 0, 0, 1439), (int)clampRange(w["end"] | 0, 0, 1439));
      }
    }

    if (b.kind == Kind::Ads1115) {
      float addr = item["offset"] | item["i2cAddr"] | 72.0f;
      b.offset = clampRange(addr, 3.0f, 119.0f);
      b.source = "ads1115";
    }
    if (b.kind == Kind::AnalogMux) {
      b.source = "cd74hc4067";
    }
    if (b.kind == Kind::AnalogChannel) {
      b.input = cleanText(item["input"] | "", 16);
      if (b.channel < 0) b.channel = 0;
      if (b.channel > 15) b.channel = 15;
      // vstup ve voltech (0–3,3 V na GPIO, do 6,1 V na ADS1115); výsledek = výstup min…max.
      // Dřív obecné meze (vstup 22–32, posun ±50, násobek do 20) a výstup min/max ze stránky se zahodil.
      b.inMin = clampRange(item["inMin"] | 0.0f, -10, 10);
      b.inMax = clampRange(item["inMax"] | 3.3f, -10, 10);
      if (!item["outMin"].isNull() || !item["outMax"].isNull()) {
        float lo = clampRange(item["outMin"] | 0.0f, -100000, 100000);
        float hi = clampRange(item["outMax"] | 100.0f, -100000, 100000);
        b.offset = lo;
        b.scale = hi - lo;
      } else {
        b.offset = clampRange(item["offset"] | 0.0f, -100000, 100000);
        b.scale = clampRange(item["scale"] | 100.0f, -200000, 200000);
      }
    }
    if (b.kind == Kind::BinarySensor) {
      b.on = item["on"] | false;
    }
    if (b.kind == Kind::PixelStrip) {
      b.rgbR = (int)clampRange(item["r"] | (float)b.rgbR, 0, 255);
      b.rgbG = (int)clampRange(item["g"] | (float)b.rgbG, 0, 255);
      b.rgbB = (int)clampRange(item["b"] | (float)b.rgbB, 0, 255);
      b.rgbBrightness = (int)clampRange(item["brightness"] | (float)b.rgbBrightness, 0, 100);
      b.rgbEffect = cleanText(item["rgbEffect"] | "solid", 12);
      if (b.rgbEffect != "blink" && b.rgbEffect != "breathe" && b.rgbEffect != "off" && b.rgbEffect != "alert") b.rgbEffect = "solid";
      b.rgbBlinkMs = (int)clampRange(item["rgbBlinkMs"] | 500.0f, 100, 10000);
      b.pixelCount = (int)clampRange(item["pixelCount"] | 8.0f, 1, 64);
      b.pixelIndex = (int)clampRange(item["pixelIndex"] | 0.0f, 0, (float)(b.pixelCount - 1));
      b.rgbAll = item["rgbAll"] | false;
      // stránka mění „metric“; „pixelOrder“ je jen pro starší nástroje — metric má přednost
      const char *ord = item["metric"] | (item["pixelOrder"] | "grb");
      b.metric = (!strcmp(ord, "rgb")) ? "rgb" : "grb";
    }
    if (b.kind == Kind::I2cBus) {
      b.source = "i2c";
    }
    if (b.kind == Kind::OneWireBus) {
      b.source = "onewire";
    }
    if (b.kind == Kind::SpiBus) {
      b.source = "spi";
      b.pin2 = item["pin2"] | item["mosi"] | b.pin2;
      b.v4 = clampRange(item["miso"] | item["v4"] | -1.0f, -1.0f, 48.0f);
      b.kh = clampRange(item["cs"] | item["kh"] | -1.0f, -1.0f, 48.0f);
    }

    if (b.kind == Kind::Sensor && b.source == "ntc") b.mode = strcmp(item["mode"] | "", "vcc") == 0 ? "vcc" : "";  // NTC k 3V3 (KY-013/KY-028) nebo k GND
    if (b.kind == Kind::DigitalOut) {
      // IR vysílač (KY-005): spínač, který při zapnutí pošle kód NEC (adresa + tlačítko)
      if (strcmp(item["source"] | "", "ir") == 0) {
        b.source = "ir";
        b.irAddr = (uint16_t)clampRange(item["irAddr"] | 0.0f, 0, 65535);
        b.irCmd = (uint8_t)clampRange(item["irCmd"] | 0.0f, 0, 255);
      } else if (strcmp(item["source"] | "", "ky019") == 0) {
        b.source = "ky019";  // jen pro obrázek zapojení na stránce
      }
      int pm = item["pulseMs"] | 0;
      b.pulseMs = pm <= 0 ? 0 : (pm < 100 ? 100 : (pm > 60000 ? 60000 : pm));
      long ao = item["autoOffSec"] | 0L;
      b.autoOffSec = (ao <= 0 || b.pulseMs > 0) ? 0 : (ao > 86400 ? 86400 : (int)ao);
    }
    if (b.kind == Kind::Sensor || b.kind == Kind::Temperature) b.also = String((const char *)(item["also"] | ""));
    if (b.kind == Kind::Sensor || b.kind == Kind::Temperature || b.kind == Kind::AnalogChannel) {
      // v3.3 záznam: jen nabízené hodnoty (stejné jako LOG_EVERY / LOG_KEEP v logic.mjs)
      static const int kEvery[] = {60, 300, 600, 900, 1800, 3600};
      static const int kKeep[] = {1, 3, 7, 14, 30, 90, 365};
      int ev = item["logEvery"] | 0, kp = item["logKeep"] | 7;
      b.logEvery = 0;
      for (int v : kEvery) if (v == ev) b.logEvery = v;
      b.logKeep = 7;
      for (int v : kKeep) if (v == kp) b.logKeep = v;
    }
    if (b.kind == Kind::Cover) b.travel = clampRange(item["travel"] | 20.0f, 2, 300);
    if (b.kind == Kind::Stepper) {
      b.stepCount = (int)clampRange(item["stepCount"] | 3200.0f, 10, 1000000);
      b.speed = clampRange(item["speed"] | 800.0f, 10, 10000);
      b.accel = clampRange(item["accel"] | 1600.0f, 10, 50000);
      b.pin3 = item["pin3"] | -1;
      b.pin4 = item["pin4"] | -1;
      b.relax = item["relax"] | false;
      b.invert = item["invert"] | false;
    }
    if (b.kind == Kind::Motor) {
      b.mode = strcmp(item["mode"] | "in1in2", "pwmdir") == 0 ? "pwmdir" : "in1in2";
      b.travel = clampRange(item["travel"] | 1.0f, 0, 30);
      b.manualValue = clampRange(item["manualValue"] | 0.0f, -100, 100);
      b.freq = item["freq"] | 1000;
      if (b.freq < 100 || b.freq > 20000) b.freq = 1000;
    }
    if (b.kind == Kind::Buzzer) {
      b.passive = item["passive"] | false;
      b.freq = item["freq"] | 2700;
      if (b.freq < 200 || b.freq > 8000) b.freq = 2700;
      const char *bm = item["mode"] | "pip";
      static const char *const ok[] = {"pip", "pip2", "pip3", "dingdong", "alarm", "trvale"};
      b.mode = "pip";
      for (auto m : ok) if (!strcmp(bm, m)) b.mode = m;
    }
    if (b.kind == Kind::Servo) {
      b.rangeDeg = clampRange(item["rangeDeg"] | 180.0f, 90, 360);
      b.angleMin = clampRange(item["angleMin"] | 0.0f, 0, b.rangeDeg);
      b.angleMax = clampRange(item["angleMax"] | b.rangeDeg, 0, b.rangeDeg);
      if (b.angleMax < b.angleMin) { float t = b.angleMin; b.angleMin = b.angleMax; b.angleMax = t; }
      b.usMin = (int)clampRange(item["usMin"] | 500.0f, 300, 1500);
      b.usMax = (int)clampRange(item["usMax"] | 2500.0f, 1500, 2800);
      b.speed = clampRange(item["speed"] | 0.0f, 0, 2000);
      b.relax = item["relax"] | false;
    }

    if (b.kind == Kind::Doser) {
      if (b.scale < 0.01f) b.scale = 1.0f;
      if (b.kh < 0.1f) b.kh = 500.0f;
    }

    if (b.kind == Kind::PwmGroup || b.kind == Kind::Display) {
      int count = 0;
      const int maxMembers = 12;
      for (JsonVariant mid : item["members"].as<JsonArray>()) {
        if (count++ >= maxMembers) {
          err = b.kind == Kind::Display
            ? L("Displej má nejvýše 12 řádků.", "A display has at most 12 rows.")
            : (L("„", "“") + b.name + L("“ má příliš mnoho kanálů.", "” has too many channels."));
          return false;
        }
        String id = cleanText(mid.as<const char *>(), 16);
        if (!id.length()) id = cleanText(String(mid.as<String>()).c_str(), 16);
        if (!validId(id)) {
          err = L("„", "“") + b.name + L("“ má neplatný odkaz.", "” has an invalid link.");
          return false;
        }
        b.members.push_back(id);
      }
    }

    if (b.kind == Kind::Rule) {
      String join = cleanText(item["join"] | "and", 8);
      b.join = knownJoin(join) ? join : "and";
      if (!readConds(item["when"], b.when, b.name, err)) return false;
      if (!readConds(item["reset"], b.reset, b.name, err)) return false;
      if (!readActs(item["then"], b.thenDo, b.name, err)) return false;
      if (!readActs(item["else"], b.elseDo, b.name, err)) return false;
      int stepCount = 0;
      for (JsonObject st : item["steps"].as<JsonArray>()) {
        if (stepCount++ >= 8) {
          err = L("„", "“") + b.name + L("“ má příliš dlouhý řetěz.", "” has too long a chain.");
          return false;
        }
        Step step;
        String stepJoin = cleanText(st["join"] | "", 8);
        step.join = knownJoin(stepJoin) ? stepJoin : b.join;
        if (!readConds(st["when"], step.when, b.name, err)) return false;
        if (!readConds(st["reset"], step.reset, b.name, err)) return false;
        if (!readActs(st["then"], step.thenDo, b.name, err)) return false;
        if (!readActs(st["else"], step.elseDo, b.name, err)) return false;
        if (!st["layout"].isNull()) {
          String tmp;
          serializeJson(st["layout"], tmp);
          step.layoutJson = tmp;
        }
        b.steps.push_back(step);
      }
      if (!b.steps.empty()) {
        if (b.steps[0].join == "rs" && b.steps[0].reset.empty()) b.steps[0].reset = b.reset;
        b.join = b.steps[0].join;
        b.when = b.steps[0].when;
        b.reset = b.steps[0].reset;
        b.thenDo = b.steps[0].thenDo;
        b.elseDo = b.steps[0].elseDo;
      } else {
        Step step;
        step.join = b.join;
        step.when = b.when;
        step.reset = b.reset;
        step.thenDo = b.thenDo;
        step.elseDo = b.elseDo;
        b.steps.push_back(step);
      }
      int nodeCount = 0;
      for (JsonObject n : item["graph"]["nodes"].as<JsonArray>()) {
        if (nodeCount++ >= 24) {
          err = L("„", "“") + b.name + L("“ má příliš mnoho bloků.", "” has too many blocks.");
          return false;
        }
        GNode gn;
        gn.id = cleanText(n["id"] | "", 16);
        gn.kind = cleanText(n["kind"] | "", 8);
        String gj = cleanText(n["join"] | "and", 16);
        gn.join = knownJoin(gj) ? gj : "and";
        gn.cardId = cleanText(n["cardId"] | "", 16);
        gn.op = cleanText(n["op"] | "gt", 8);
        gn.act = cleanText(n["act"] | "on", 8);
        if (gn.act != "pwm" && gn.act != "on" && gn.act != "off" && gn.act != "own" && gn.act != "rgb" && gn.act != "dose") gn.act = "on";
        gn.value = clampRange(n["value"] | 0.0f, -100000, 100000);
        gn.value2 = clampRange(n["value2"] | 0.0f, -100000, 100000);
        gn.neg = n["not"] | false;
        gn.rgbR = (int)clampRange(n["r"] | 64.0f, 0, 255);
        gn.rgbG = (int)clampRange(n["g"] | 128.0f, 0, 255);
        gn.rgbB = (int)clampRange(n["b"] | 255.0f, 0, 255);
        gn.rgbAddr = (int)clampRange(n["address"] | 0.0f, 0, 63);
        gn.rgbEffect = cleanText(n["rgbEffect"] | "", 12);
        if (gn.rgbEffect != "solid" && gn.rgbEffect != "blink" && gn.rgbEffect != "breathe" && gn.rgbEffect != "off") gn.rgbEffect = "";
        gn.rgbBlinkMs = (int)clampRange(n["rgbBlinkMs"] | 500.0f, 100, 10000);
        gn.rgbAll = n["rgbAll"] | false;
        gn.x = (int)clampRange(n["x"] | 0, 0, 4000);
        gn.y = (int)clampRange(n["y"] | 0, 0, 4000);
        if (!gn.id.length()) continue;
        b.gNodes.push_back(gn);
      }
      int edgeCount = 0;
      for (JsonObject e : item["graph"]["edges"].as<JsonArray>()) {
        if (edgeCount++ >= 40) {
          err = L("„", "“") + b.name + L("“ má příliš mnoho propojek.", "” has too many links.");
          return false;
        }
        GEdge ge;
        ge.id = cleanText(e["id"] | "", 16);
        ge.from = cleanText(e["from"] | "", 16);
        ge.fromPort = cleanText(e["fromPort"] | "out", 8);
        ge.to = cleanText(e["to"] | "", 16);
        ge.toPort = cleanText(e["toPort"] | "in", 8);
        if (!ge.from.length() || !ge.to.length()) continue;
        b.gEdges.push_back(ge);
      }
    }

    PinUse use = pinUse(b);
    if (use == PinUse::None) {
      b.pin = -1;
      b.pin2 = -1;
    } else {
      b.pin = item["pin"] | -1;
      // druhý pin: I2C (SCL), dvoupinová čidla, pohony, displeje (TM1637 DIO, ST7735 DC, LCD) a SPI (MOSI)
      bool two = use == PinUse::I2c || (b.kind == Kind::Sensor && sensorIsDual(b.source)) || b.kind == Kind::Cover || b.kind == Kind::Motor ||
                 b.kind == Kind::Stepper || b.kind == Kind::Display || b.kind == Kind::SpiBus;
      b.pin2 = two ? (b.kind == Kind::SpiBus ? (item["pin2"] | item["mosi"] | -1) : (item["pin2"] | -1)) : -1;
      if (b.kind == Kind::Sensor && sensorIsDual(b.source) && (b.pin2 < 0 || b.pin2 == b.pin)) {
        err = L("„", "“") + b.name + L("“ potřebuje dva různé piny.", "” needs two different pins.");
        return false;
      }
    }
    if (b.kind == Kind::AnalogMux) {
      // výběr kanálu S0–S3 a EN: vlastní klíče, -1 = nepoužito (dřív se brala pole PWM: 5000 / GPIO 0)
      b.pin2 = item["s0"] | -1;
      b.freq = item["s1"] | -1;
      b.fadeMs = item["s2"] | -1;
      b.fadeStep = item["s3"] | -1;
      b.fadeStepMs = item["en"] | -1;
    }
    if (b.kind == Kind::BoardRgb && !boardRgbPinOk(b.pin)) b.pin = boardRgbDefault();

    if (b.kind == Kind::PwmMap && !(b.inMax > b.inMin)) {
      err = L("„", "“") + b.name + L("“ má horní teplotu nižší než spodní.", "” has the upper temperature lower than the lower one.");
      return false;
    }
    next.blocks.push_back(b);
    index++;
  }

  {
    const int kBoardPin = boardRgbDefault();
    bool haveRgb = false;
    for (auto &b : next.blocks) if (b.kind == Kind::BoardRgb) haveRgb = true;
  std::vector<String> dropIds;
  bool converted = false;
  for (auto &b : next.blocks) {
    if (kBoardPin < 0 || b.pin != kBoardPin) continue;  // ESP32 bez RGB LED: -1 = jen „pin nevybrán“
    if (b.kind != Kind::PwmCurve && b.kind != Kind::PwmMap) continue;
    if (haveRgb) {
      dropIds.push_back(b.id);
      continue;
    }
    if (!converted) {
      int ch = (int)clampRange(b.manualValue / 100.0f * 255.0f, 0, 255);
      b.kind = Kind::BoardRgb;
      b.pin = kBoardPin;
      b.rgbR = ch;
      b.rgbG = ch;
      b.rgbB = ch;
      b.rgbBrightness = 100;
      b.rgbEffect = "solid";
      b.rgbBlinkMs = 500;
      b.manual = true;
      if (b.appearance == "graf" || b.appearance == "cislo" || b.appearance == "posuvnik") b.appearance = "swatch";
      haveRgb = true;
      converted = true;
    } else {
      dropIds.push_back(b.id);
    }
  }
  if (!dropIds.empty()) {
    next.blocks.erase(
      std::remove_if(next.blocks.begin(), next.blocks.end(), [&](const Block &blk) {
        for (auto &id : dropIds) if (blk.id == id) return true;
        return false;
      }),
      next.blocks.end());
    for (auto &g : next.blocks) {
      if (g.kind != Kind::PwmGroup) continue;
      g.members.erase(
        std::remove_if(g.members.begin(), g.members.end(), [&](const String &mid) {
          for (auto &id : dropIds) if (mid == id) return true;
          return false;
        }),
        g.members.end());
    }
  }
  }

  int busSda = -2;
  int busScl = -2;
  String busName;
  for (auto &b : next.blocks) {
    if (b.kind == Kind::BoardRgb) {
      if (boardRgbDefault() < 0) {
        err = String("Deska ") + boardChipName() + L(" nemá barevnou LED — použij LED pásek na volném pinu.", " has no colour LED — use an LED strip on a free pin.");
        return false;
      }
      continue;
    }
    if ((b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap) && boardRgbPinOk(b.pin)) {
      err = "GPIO " + String(b.pin) + L(" je jen pro signalní LED desky (board_rgb).", " is only for the board's signal LED (board_rgb).");
      return false;
    }
    PinUse use = pinUse(b);
    if (use == PinUse::None) continue;
    if (!pinOk(b.pin) && !(b.kind == Kind::PixelStrip && boardRgbPinOk(b.pin))) {  // pásek smí i na LED desky
      err = "GPIO " + String(b.pin) + L(" u „", " in “") + b.name + L("“ na desce ", "” on the board ") + boardChipName() + L(" nelze použít. Volné jsou: ", " can't be used. Free ones are: ") + boardPinsText() + ".";
      return false;
    }
    if (boardPinInputOnly(b.pin) && !pinMayBeInputOnly(b, 1)) {
      err = "GPIO " + String(b.pin) + L(" umí jen vstup — „", " is input only — “") + b.name + L("“ potřebuje pin, který umí i výstup.", "” needs a pin that can also output.");
      return false;
    }
    // druhý pin dvoupinových čidel (HX711, HC-SR04, enkodér, UART…) — dřív se nekontroloval (piny flash → zamrznutí)
    if (b.kind == Kind::Sensor && sensorIsDual(b.source) && !pinOk(b.pin2)) {
      err = "GPIO " + String(b.pin2) + L(" u „", " in “") + b.name + L("“ na desce ", "” on the board ") + boardChipName() + L(" nelze použít.", " can't be used.");
      return false;
    }
    if (b.pin2 >= 0 && boardPinInputOnly(b.pin2) && !pinMayBeInputOnly(b, 2)) {
      err = "GPIO " + String(b.pin2) + L(" umí jen vstup — u „", " is input only — in “") + b.name + L("“ nejde.", "” it won't work.");
      return false;
    }
    if (needsAnalog(b) && !boardPinAnalog(b.pin)) {
      err = String(L("„", "“")) + b.name + L("“ měří napětí — na desce ", "” measures voltage — on the board ") + boardChipName() + L(" to jde jen na analogových pinech.", " that only works on analog pins.");
      return false;
    }
    if (use == PinUse::I2c) {
      if (!pinOk(b.pin2)) {
        err = L("SCL u „", "SCL in “") + b.name + L("“ nelze použít.", "” can't be used.");
        return false;
      }
      if (b.pin2 == b.pin) {
        err = L("SDA a SCL u „", "SDA and SCL in “") + b.name + L("“ musí být různé.", "” must be different.");
        return false;
      }
      if (busSda != -2 && (busSda != b.pin || busScl != b.pin2)) {
        err = L("I2C může být jen jedna sběrnice. „", "There can be only one I2C bus. “") + busName + L("“ a „", "” and “") + b.name + L("“ se liší.", "” differ.");
        return false;
      }
      busSda = b.pin;
      busScl = b.pin2;
      busName = b.name;
    }
  }
  for (auto &b : next.blocks) {
    PinUse use = pinUse(b);
    if (use != PinUse::Exclusive && use != PinUse::SharedDht) continue;
    for (auto &other : next.blocks) {
      if (other.id == b.id) continue;
      PinUse otherUse = pinUse(other);
      if (otherUse == PinUse::None) continue;
      bool sameData = other.pin == b.pin || (otherUse == PinUse::I2c && (other.pin == b.pin || other.pin2 == b.pin));
      if (!sameData) continue;
      if (use == PinUse::SharedDht && otherUse == PinUse::SharedDht && other.source == b.source && other.pin == b.pin) continue;
      err = "GPIO " + String(b.pin) + L(" je u „", " is used by “") + other.name + L("“ i u „", "” and also by “") + b.name + L("“.", "”.");
      return false;
    }
  }
  // v3: druhý pin u HX711 / HC-SR04 nesmí kolidovat s ničím jiným.
  for (auto &b : next.blocks) {
    if (b.kind != Kind::Sensor || !sensorIsDual(b.source)) continue;
    for (auto &other : next.blocks) {
      if (other.id == b.id || pinUse(other) == PinUse::None) continue;
      bool hit = other.pin == b.pin2 || (pinUse(other) == PinUse::I2c && other.pin2 == b.pin2) ||
                 (other.kind == Kind::Sensor && sensorIsDual(other.source) && (other.pin2 == b.pin2 || other.pin2 == b.pin));
      if (!hit) continue;
      err = "GPIO " + String(b.pin2) + L(" je u „", " is used by “") + other.name + L("“ i u „", "” and also by “") + b.name + L("“.", "”.");
      return false;
    }
  }
  // v3.1: další vlastní piny (roleta DOLŮ…) nesmí kolidovat s ničím jiným.
  for (auto &b : next.blocks) {
    int ex[6];
    int n = ownExtraPins(b, ex);
    for (int i = 0; i < n; i++) {
      int p = ex[i];
      if (!pinOk(p) || boardRgbPinOk(p)) {
        err = "GPIO " + String(p) + L(" u „", " in “") + b.name + L("“ na desce ", "” on the board ") + boardChipName() + L(" nelze použít.", " can't be used.");
        return false;
      }
      int which = (b.kind == Kind::SpiBus && p == (int)b.v4) ? 5 : (b.kind == Kind::Stepper && p == b.pin4) ? 4 : (p == b.pin3 ? 3 : 2);
      if (boardPinInputOnly(p) && !pinMayBeInputOnly(b, which)) {
        err = "GPIO " + String(p) + L(" umí jen vstup — u „", " is input only — in “") + b.name + L("“ nejde.", "” it won't work.");
        return false;
      }
      if (p == b.pin) {
        err = L("„", "“") + b.name + L("“ potřebuje různé piny.", "” needs different pins.");
        return false;
      }
      for (auto &o : next.blocks) {
        PinUse ou = pinUse(o);
        bool hit = false;
        if (o.id != b.id && ou != PinUse::None) {
          hit = o.pin == p || (ou == PinUse::I2c && o.pin2 == p) || (o.kind == Kind::Sensor && sensorIsDual(o.source) && o.pin2 == p);
        }
        int ox[6];
        int on = ownExtraPins(o, ox);
        for (int j = 0; j < on && !hit; j++) if (ox[j] == p && (o.id != b.id || j != i)) hit = true;
        if (!hit) continue;
        err = "GPIO " + String(p) + L(" je u „", " is used by “") + o.name + L("“ i u „", "” and also by “") + b.name + L("“.", "”.");
        return false;
      }
    }
  }
  if (busSda != -2) {
    for (auto &b : next.blocks) {
      PinUse use = pinUse(b);
      if (use != PinUse::Exclusive && use != PinUse::SharedDht) continue;
      if (b.pin == busSda || b.pin == busScl) {
        err = L("GPIO sběrnice I2C je už použité jiným prvkem.", "A GPIO of the I2C bus is already used by another part.");
        return false;
      }
    }
  }
  {
    int rgbN = 0;
    for (auto &b : next.blocks) if (b.kind == Kind::BoardRgb) rgbN++;
    if (rgbN > 1) {
      err = L("Vestavěnou RGB LED lze mít jen jednou.", "The built-in RGB LED can be used only once.");
      return false;
    }
  }
  for (auto &b : next.blocks) {
    if (b.kind != Kind::Thermostat && b.kind != Kind::PwmMap) continue;
    bool found = false;
    for (auto &other : next.blocks) {
      if (other.id != b.input) continue;
      if (b.kind == Kind::Thermostat && isTempInput(other)) found = true;
      if (b.kind == Kind::PwmMap && isValueInput(other)) found = true;
    }
    if (!found) {
      err = b.kind == Kind::Thermostat ? L("„", "“") + b.name + L("“ nemá teploměr.", "” has no thermometer.") : L("„", "“") + b.name + L("“ nemá vstup.", "” has no input.");
      return false;
    }
  }
  for (auto &b : next.blocks) {
    if (b.kind != Kind::PwmGroup) continue;
    for (auto &mid : b.members) {
      bool found = false;
      for (auto &other : next.blocks) {
        if (other.id == mid && (other.kind == Kind::PwmCurve || other.kind == Kind::PwmMap)) found = true;
      }
      if (!found) {
        err = L("„", "“") + b.name + L("“ má neplatný kanál.", "” has an invalid channel.");
        return false;
      }
    }
  }
  for (auto &b : next.blocks) {
    if (b.kind != Kind::Rule) continue;
    const std::vector<Cond> *conds[2] = {&b.when, &b.reset};
    for (auto *list : conds) {
      for (auto &c : *list) {
        if (!c.id.length()) continue;
        bool found = false;
        for (auto &other : next.blocks) if (other.id == c.id) found = true;
        if (!found) {
          err = L("„", "“") + b.name + L("“ odkazuje na neznámou kartu.", "” refers to an unknown card.");
          return false;
        }
      }
    }
    const std::vector<Act> *lists[2] = {&b.thenDo, &b.elseDo};
    for (auto &step : b.steps) {
      for (auto &c : step.reset) {
        if (!c.id.length()) continue;
        bool found = false;
        for (auto &other : next.blocks) if (other.id == c.id) found = true;
        if (!found) {
          err = L("„", "“") + b.name + L("“ odkazuje na neznámou kartu.", "” refers to an unknown card.");
          return false;
        }
      }
      for (auto &c : step.when) {
        if (!c.id.length()) continue;
        bool found = false;
        for (auto &other : next.blocks) if (other.id == c.id) found = true;
        if (!found) {
          err = L("„", "“") + b.name + L("“ odkazuje na neznámou kartu.", "” refers to an unknown card.");
          return false;
        }
      }
      const std::vector<Act> *more[2] = {&step.thenDo, &step.elseDo};
      for (auto *list : more) {
        for (auto &a : *list) {
          if (!a.id.length()) continue;
          const Block *target = nullptr;
          for (auto &other : next.blocks) if (other.id == a.id) target = &other;
          bool writable = target && (target->kind == Kind::PwmCurve || target->kind == Kind::PwmMap || target->kind == Kind::DigitalOut || target->kind == Kind::DigitalSchedule || target->kind == Kind::BoardRgb || target->kind == Kind::PixelStrip || target->kind == Kind::Doser || target->kind == Kind::Notify || target->kind == Kind::Buzzer || isMotionKind(target->kind));
          if (!writable) {
            err = L("„", "“") + b.name + L("“ může nastavit jen světlo, spínač, dávkovač, motor nebo signalní LED.", "” can only set a light, switch, doser, motor or signal LED.");
            return false;
          }
        }
      }
    }
    for (auto *list : lists) {
      for (auto &a : *list) {
        if (!a.id.length()) continue;
        const Block *target = nullptr;
        for (auto &other : next.blocks) if (other.id == a.id) target = &other;
        bool writable = target && (target->kind == Kind::PwmCurve || target->kind == Kind::PwmMap || target->kind == Kind::DigitalOut || target->kind == Kind::DigitalSchedule || target->kind == Kind::BoardRgb || target->kind == Kind::PixelStrip || target->kind == Kind::Doser || target->kind == Kind::Notify || target->kind == Kind::Buzzer || isMotionKind(target->kind));
        if (!writable) {
          err = L("„", "“") + b.name + L("“ může nastavit jen světlo, spínač, dávkovač, motor nebo signalní LED.", "” can only set a light, switch, doser, motor or signal LED.");
          return false;
        }
      }
    }
  }

  if (doc["panels"].is<JsonArray>()) {
    for (JsonObject p : doc["panels"].as<JsonArray>()) {
      if (next.panels.size() >= 8) {
        err = L("Nejvýše 8 panelů.", "At most 8 panels.");
        return false;
      }
      Panel pan;
      pan.id = cleanText(p["id"] | "", 16);
      pan.name = cleanText(p["name"] | "", 40);
      if (!validId(pan.id) || !pan.name.length()) continue;
      for (JsonVariant bid : p["blockIds"].as<JsonArray>()) {
        String id = cleanText(bid.as<const char *>(), 16);
        if (validId(id)) pan.blockIds.push_back(id);
      }
      next.panels.push_back(pan);
    }
  }
  next.activePanel = cleanText(doc["activePanel"] | "", 16);

  for (auto &b : next.blocks) {
    if (b.kind == Kind::AnalogChannel && b.input.length()) {
      bool found = false;
      for (auto &hub : next.blocks) {
        if (hub.id == b.input && (hub.kind == Kind::Ads1115 || hub.kind == Kind::AnalogMux)) found = true;
      }
      if (!found) {
        err = L("„", "“") + b.name + L("“ nemá platný analogový vstup.", "” has no valid analog input.");
        return false;
      }
    }
    if (b.busId.length()) {
      bool found = false;
      for (auto &bus : next.blocks) {
        if (bus.id == b.busId && (bus.kind == Kind::I2cBus || bus.kind == Kind::OneWireBus || bus.kind == Kind::SpiBus)) found = true;
      }
      if (!found) {
        err = L("„", "“") + b.name + L("“ nemá platnou sběrnici.", "” has no valid bus.");
        return false;
      }
    }
  }

  cfg = next;
  return true;
}

String configToJson(const AppConfig &cfg, bool hideSecrets) {
  JsonDocument doc;
  doc["version"] = 1;
  doc["bakeId"] = cfg.bakeId;
  JsonObject wifi = doc["wifi"].to<JsonObject>();
  wifi["ssid"] = cfg.ssid;
  wifi["password"] = hideSecrets ? "" : cfg.pass;
  if (hideSecrets && cfg.pass.length()) wifi["passSet"] = true;
  wifi["apPass"] = hideSecrets ? "" : cfg.apPass;
  if (hideSecrets && cfg.apPass.length()) wifi["apPassSet"] = true;
  JsonObject sec = doc["security"].to<JsonObject>();
  if (hideSecrets) sec["pinSet"] = cfg.pinHash.length() > 0;
  else if (cfg.pinHash.length()) sec["pinHash"] = cfg.pinHash;
  wifi["static"] = cfg.wifiStatic;
  wifi["ip"] = cfg.wifiIp;
  wifi["gateway"] = cfg.wifiGateway;
  wifi["mask"] = cfg.wifiMask;
  wifi["dns"] = cfg.wifiDns;
  JsonObject mqtt = doc["mqtt"].to<JsonObject>();
  mqtt["enabled"] = cfg.mqttEnabled;
  mqtt["host"] = cfg.mqttHost;
  mqtt["port"] = cfg.mqttPort;
  mqtt["user"] = cfg.mqttUser;
  mqtt["password"] = hideSecrets ? "" : cfg.mqttPass;
  if (hideSecrets && cfg.mqttPass.length()) mqtt["passSet"] = true;
  mqtt["prefix"] = cfg.mqttPrefix.length() ? cfg.mqttPrefix : "esp_os";
  if (cfg.storage.length()) doc["storage"] = cfg.storage;
  JsonObject en = doc["espnow"].to<JsonObject>();
  en["share"] = cfg.espnowShare;
  doc["feedMin"] = cfg.feedMin;
  if (cfg.tz.length()) doc["tz"] = cfg.tz;
  if (!cfg.reminders.empty()) {
    JsonArray rs = doc["reminders"].to<JsonArray>();
    for (auto &m : cfg.reminders) {
      JsonObject r = rs.add<JsonObject>();
      r["id"] = m.id;
      r["text"] = m.text;
      r["days"] = m.days;
      if (m.last.length()) r["last"] = m.last;
    }
  }
  en["name"] = cfg.espnowName;
  // skupina ESP-NOW = sdílené tajemství desek; bez PINu ji čtenář nedostane
  bool hideGroup = hideSecrets && cfg.espnowGroup.length();
  en["group"] = hideGroup ? String() : cfg.espnowGroup;
  if (hideGroup) en["groupSet"] = true;
  JsonArray blocks = doc["blocks"].to<JsonArray>();
  for (auto &b : cfg.blocks) {
    JsonObject o = blocks.add<JsonObject>();
    o["id"] = b.id;
    o["kind"] = kindName(b.kind);
    o["name"] = b.name;
    o["appearance"] = b.appearance;
    o["pinned"] = b.pinned;
    if (b.bootOff) o["bootOff"] = true;
    if (b.feedPause) o["feedPause"] = true;
    if (b.calAt.length()) o["calAt"] = b.calAt;
    if (b.dayMaxMin > 0) o["dayMaxMin"] = b.dayMaxMin;
    o["order"] = b.order;
    o["x"] = b.x;
    o["y"] = b.y;
    o["w"] = b.w;
    o["h"] = b.h;
    o["pin"] = b.pin;
    if (b.kind == Kind::PwmCurve || b.kind == Kind::PwmMap) {
      o["freq"] = b.freq;
      o["invert"] = b.invert;
      o["manual"] = b.manual;
      o["manualValue"] = b.manualValue;
      if (b.fadeMs > 0) o["fadeMs"] = b.fadeMs;
      if (b.fadeStep > 0) o["fadeStep"] = b.fadeStep;
      if (b.fadeStepMs > 0) o["fadeStepMs"] = b.fadeStepMs;
    }
    if (b.kind == Kind::PwmCurve) {
      JsonArray pts = o["points"].to<JsonArray>();
      for (auto &p : b.points) {
        JsonObject po = pts.add<JsonObject>();
        po["t"] = p.t;
        po["v"] = p.v;
      }
    }
    if (b.kind == Kind::PwmMap) {
      o["input"] = b.input;
      o["inMin"] = b.inMin;
      o["inMax"] = b.inMax;
      o["outMin"] = b.outMin;
      o["outMax"] = b.outMax;
    }
    if (b.kind == Kind::BoardRgb || b.kind == Kind::PixelStrip) {
      o["r"] = b.rgbR;
      o["g"] = b.rgbG;
      o["b"] = b.rgbB;
      o["brightness"] = b.rgbBrightness;
      o["rgbEffect"] = b.rgbEffect;
      o["rgbBlinkMs"] = b.rgbBlinkMs;
      o["pixelCount"] = b.pixelCount;
      o["pixelIndex"] = b.pixelIndex;
      o["rgbAll"] = b.rgbAll;
      o["manual"] = true;
      if (b.kind == Kind::PixelStrip) { o["pixelOrder"] = b.metric == "rgb" ? "rgb" : "grb"; o["metric"] = o["pixelOrder"]; }
    }
    if (b.busId.length()) o["busId"] = b.busId;
    if (b.kind == Kind::Schedule) {
      o["weekdays"] = b.weekdays;
      JsonArray wins = o["windows"].to<JsonArray>();
      for (auto &w : b.windows) {
        JsonObject wo = wins.add<JsonObject>();
        wo["start"] = w.start;
        wo["end"] = w.end;
      }
    }
    if (b.kind == Kind::BinarySensor) {
      o["activeLow"] = b.activeLow;
      o["invert"] = b.activeLow;
      o["on"] = b.on;
      if (b.source.length() && b.source != "sim") o["source"] = b.source;
    }
    if (b.kind == Kind::Ads1115) {
      o["offset"] = (int)b.offset;  // stránka čte „offset“ (dřív „i2cAddr“ → po načtení prázdné pole)
      o["pin2"] = b.pin2;
    }
    if (b.kind == Kind::AnalogMux) {
      o["s0"] = b.pin2;
      o["s1"] = b.freq;
      o["s2"] = b.fadeMs;
      o["s3"] = b.fadeStep;
      o["en"] = b.fadeStepMs;
      o["invert"] = b.invert;
    }
    if (b.kind == Kind::AnalogChannel) {
      o["input"] = b.input;
      o["channel"] = b.channel;
      o["inMin"] = b.inMin;
      o["inMax"] = b.inMax;
      o["outMin"] = b.offset;
      o["outMax"] = b.offset + b.scale;
    }
    if (b.kind == Kind::I2cBus || b.kind == Kind::OneWireBus || b.kind == Kind::SpiBus) {
      o["source"] = b.source;
      o["pin2"] = b.pin2;
      if (b.kind == Kind::SpiBus) {
        o["miso"] = b.v4;
        o["cs"] = b.kh;
      }
    }
    if (b.kind == Kind::PwmGroup || b.kind == Kind::Display) {
      JsonArray mem = o["members"].to<JsonArray>();
      for (auto &mid : b.members) mem.add(mid);
    }
    if (b.kind == Kind::PwmGroup) {
      o["mode"] = b.mode.length() ? b.mode : "scheduled";
      if (b.daylight) {
        o["daylight"] = true;
        o["lat"] = b.lat;
        o["lon"] = b.lon;
      }
    }
    if (b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule || b.kind == Kind::Thermostat || b.kind == Kind::Doser) {
      o["activeLow"] = b.activeLow;
    }
    if (b.expanderId.length()) {
      o["expanderId"] = b.expanderId;
      if (b.channel >= 0) o["channel"] = b.channel;
    }
    if (b.kind == Kind::DigitalOut || b.kind == Kind::DigitalSchedule) {
      o["on"] = b.on;
    }
    if (b.kind == Kind::DigitalOut && b.pulseMs > 0) o["pulseMs"] = b.pulseMs;
    if (b.kind == Kind::DigitalOut && b.source == "ir") {
      o["source"] = "ir";
      o["irAddr"] = b.irAddr;
      o["irCmd"] = b.irCmd;
    }
    if (b.kind == Kind::DigitalOut && b.source == "ky019") o["source"] = "ky019";
    if (b.kind == Kind::Sensor && b.source == "ntc" && b.mode.length()) o["mode"] = b.mode;
    if (b.kind == Kind::Sensor && b.source == "joystick") o["invert"] = b.invert;
    if (b.kind == Kind::DigitalOut && b.autoOffSec > 0) o["autoOffSec"] = b.autoOffSec;
    if (b.also.length()) o["also"] = b.also;
    if (b.logEvery > 0) {
      o["logEvery"] = b.logEvery;
      o["logKeep"] = b.logKeep;
    }
    if (b.kind == Kind::DigitalSchedule) {
      o["manual"] = b.manual;
      JsonArray wins = o["windows"].to<JsonArray>();
      for (auto &w : b.windows) {
        JsonObject wo = wins.add<JsonObject>();
        wo["start"] = w.start;
        wo["end"] = w.end;
      }
    }
    if (b.kind == Kind::Temperature) {
      o["source"] = b.source;
      o["offset"] = b.offset;
    }
    if ((b.kind == Kind::Temperature || b.kind == Kind::Sensor) && b.place.length()) o["place"] = b.place;
    if (b.kind == Kind::Notify) {
      o["service"] = b.source;
      // adresa webhooku nese tajný klíč (Discord, Slack, Home Assistant) — stránka ji nedostane
      // ntfy: téma je zároveň heslo ke čtení i podvrhování zpráv
      bool hideTarget = hideSecrets && (b.source == "webhook" || b.source == "ntfy") && b.nTarget.length();
      o["target"] = hideTarget ? String() : b.nTarget;
      if (hideTarget) o["targetSet"] = true;
      // token bota Telegramu je tajný — stránka (i bez PINu) ho nedostane, jen že je uložený
      // ntfy: vlastní server může nést user:heslo@
      bool hideTok = hideSecrets && (b.source == "telegram" || b.source == "ntfy") && b.nToken.length();
      o["token"] = hideTok ? String() : b.nToken;
      if (hideTok) o["tokenSet"] = true;
      o["text"] = b.nText;
      o["cooldown"] = b.nCooldown;
      o["input"] = b.input;
    }
    if (b.kind == Kind::Sensor && b.source == "encoder") {
      o["inMin"] = b.inMin;
      o["inMax"] = b.inMax;
      o["pin3"] = b.pin3;
      o["invert"] = b.invert;
    }
    if (b.kind == Kind::Sensor && sensorIsDistance(b.source)) {
      o["mode"] = b.mode.length() ? b.mode : "cm";
      o["inMin"] = b.inMin;
      o["inMax"] = b.inMax;
    }
    if (b.kind == Kind::Sensor && b.source == "counter" && b.mode.length()) o["mode"] = b.mode;
    if (b.kind == Kind::Sensor && (b.source == "max31855" || b.source == "max31865")) {
      o["pin3"] = b.pin3;
      if (b.source == "max31865") {
        o["pin4"] = b.pin4;
        if (b.mode.length()) o["mode"] = b.mode;
      }
    }
    if (b.kind == Kind::Sensor && b.source == "ble") o["bleAddr"] = b.bleAddr;
    if (b.kind == Kind::Sensor && b.source == "espnow") o["remote"] = b.remote;
    if (b.kind == Kind::Sensor || b.kind == Kind::Display) {
      o["source"] = b.source;
      o["metric"] = b.metric;
      o["offset"] = b.offset;
      o["pin2"] = b.pin2;
      o["v4"] = b.v4;
      o["v7"] = b.v7;
      o["scale"] = b.scale;
      o["kh"] = b.kh;
    }
    if (b.kind == Kind::I2cExpander) {
      o["source"] = b.source;
      o["offset"] = (int)b.offset;  // stránka čte „offset“ (dřív „i2cAddr“ → po načtení prázdné pole)
      o["pin2"] = b.pin2;
    }
    if (b.kind == Kind::Doser) {
      o["scale"] = b.scale;
      o["kh"] = b.kh;
    }
    if (b.kind == Kind::Stepper) {
      o["manualValue"] = b.manualValue;
      o["pin2"] = b.pin2;
      o["pin3"] = b.pin3;
      o["pin4"] = b.pin4;
      o["stepCount"] = b.stepCount;
      o["speed"] = b.speed;
      o["accel"] = b.accel;
      o["relax"] = b.relax;
      o["invert"] = b.invert;
    }
    if (b.kind == Kind::Motor) {
      o["manualValue"] = b.manualValue;
      o["pin2"] = b.pin2;
      o["mode"] = b.mode;
      o["travel"] = b.travel;
      o["freq"] = b.freq;
      o["invert"] = b.invert;
    }
    if (b.kind == Kind::Buzzer) {
      o["passive"] = b.passive;
      o["freq"] = b.freq;
      o["mode"] = b.mode;
    }
    if (b.kind == Kind::Cover) {
      o["manualValue"] = b.manualValue;
      o["pin2"] = b.pin2;
      o["travel"] = b.travel;
      o["activeLow"] = b.activeLow;
    }
    if (b.kind == Kind::Servo) {
      o["manualValue"] = b.manualValue;
      o["angleMin"] = b.angleMin;
      o["angleMax"] = b.angleMax;
      o["rangeDeg"] = b.rangeDeg;
      o["usMin"] = b.usMin;
      o["usMax"] = b.usMax;
      o["speed"] = b.speed;
      o["relax"] = b.relax;
    }
    if (b.uxJson.length()) {
      JsonDocument ux;
      if (!deserializeJson(ux, b.uxJson)) o["ux"] = ux.as<JsonObject>();
    }
    if (b.layoutJson.length()) {
      JsonDocument lay;
      if (!deserializeJson(lay, b.layoutJson)) {
        if (lay.is<JsonArray>()) o["layout"] = lay.as<JsonArray>();
        else o["layout"] = lay.as<JsonObject>();
      }
    }
    if (b.kind == Kind::Rule) {
      o["join"] = b.join;
      auto writeConds = [](JsonArray arr, const std::vector<Cond> &list) {
        for (auto &c : list) {
          JsonObject row = arr.add<JsonObject>();
          row["id"] = c.id;
          row["op"] = c.op;
          row["value"] = c.value;
          row["not"] = c.neg;
        }
      };
      writeConds(o["when"].to<JsonArray>(), b.when);
      writeConds(o["reset"].to<JsonArray>(), b.reset);
      auto writeActs = [](JsonArray arr, const std::vector<Act> &list) {
        for (auto &a : list) {
          JsonObject row = arr.add<JsonObject>();
          row["id"] = a.id;
          row["act"] = a.act;
          row["value"] = a.value;
          if (a.act == "dose") row["doseMl"] = a.doseMl > 0 ? a.doseMl : a.value;
          if (a.act == "rgb") {
            row["r"] = a.rgbR;
            row["g"] = a.rgbG;
            row["b"] = a.rgbB;
            row["address"] = a.rgbAddr;
            if (a.rgbEffect.length()) row["rgbEffect"] = a.rgbEffect;
            row["rgbBlinkMs"] = a.rgbBlinkMs;
            row["rgbAll"] = a.rgbAll;
          }
        }
      };
      writeActs(o["then"].to<JsonArray>(), b.thenDo);
      writeActs(o["else"].to<JsonArray>(), b.elseDo);
      JsonArray steps = o["steps"].to<JsonArray>();
      for (auto &step : b.steps) {
        JsonObject st = steps.add<JsonObject>();
        st["join"] = step.join.length() ? step.join : b.join;
        writeConds(st["when"].to<JsonArray>(), step.when);
        writeConds(st["reset"].to<JsonArray>(), step.reset);
        writeActs(st["then"].to<JsonArray>(), step.thenDo);
        writeActs(st["else"].to<JsonArray>(), step.elseDo);
        if (step.layoutJson.length()) {
          JsonDocument lay;
          if (!deserializeJson(lay, step.layoutJson)) st["layout"] = lay.as<JsonObject>();
        }
      }
      if (!b.gNodes.empty()) {
        JsonObject graph = o["graph"].to<JsonObject>();
        JsonArray nodes = graph["nodes"].to<JsonArray>();
        for (auto &n : b.gNodes) {
          JsonObject no = nodes.add<JsonObject>();
          no["id"] = n.id;
          no["kind"] = n.kind;
          no["join"] = n.join;
          no["cardId"] = n.cardId;
          no["op"] = n.op;
          no["act"] = n.act;
          no["value"] = n.value;
          no["value2"] = n.value2;
          no["not"] = n.neg;
          no["x"] = n.x;
          no["y"] = n.y;
          if (n.kind == "act" && n.act == "rgb") {
            no["r"] = n.rgbR;
            no["g"] = n.rgbG;
            no["b"] = n.rgbB;
            no["address"] = n.rgbAddr;
            if (n.rgbEffect.length()) no["rgbEffect"] = n.rgbEffect;
            no["rgbBlinkMs"] = n.rgbBlinkMs;
            no["rgbAll"] = n.rgbAll;
          }
        }
        JsonArray edges = graph["edges"].to<JsonArray>();
        for (auto &e : b.gEdges) {
          JsonObject eo = edges.add<JsonObject>();
          eo["id"] = e.id;
          eo["from"] = e.from;
          eo["fromPort"] = e.fromPort;
          eo["to"] = e.to;
          eo["toPort"] = e.toPort;
        }
      }
    }
    if (b.kind == Kind::Thermostat) {
      o["input"] = b.input;
      o["mode"] = b.mode;
      o["target"] = b.target;
      o["hysteresis"] = b.hysteresis;
      o["tmin"] = b.tmin;
      o["tmax"] = b.tmax;
    }
  }
  if (!cfg.panels.empty()) {
    JsonArray pans = doc["panels"].to<JsonArray>();
    for (auto &p : cfg.panels) {
      JsonObject po = pans.add<JsonObject>();
      po["id"] = p.id;
      po["name"] = p.name;
      JsonArray bids = po["blockIds"].to<JsonArray>();
      for (auto &id : p.blockIds) bids.add(id);
    }
  }
  if (cfg.activePanel.length()) doc["activePanel"] = cfg.activePanel;
  String out;
  serializeJson(doc, out);
  return out;
}

void saveNow() {
  savePending = false;
  if (!fsOk) return;
  // nejdřív do dočasného souboru, pak přejmenovat — výpadek proudu při zápisu dřív smazal celý návrh i PIN
  String json = configToJson(gCfg);
  File file = LittleFS.open("/config.tmp", "w");
  if (!file) {
    Serial.println("Ulozeni nastaveni selhalo");
    return;
  }
  size_t wrote = file.print(json);
  file.close();
  if (wrote != json.length()) {
    Serial.println("Ulozeni nastaveni selhalo (malo mista)");
    LittleFS.remove("/config.tmp");
    return;
  }
  if (!LittleFS.rename("/config.tmp", "/config.json")) {
    LittleFS.remove("/config.json");
    LittleFS.rename("/config.tmp", "/config.json");
  }
}

void requestSave() {
  savePending = true;
  saveAt = millis() + 800;
}

void cancelSave() { savePending = false; }

void storeLoop() {
  if (savePending && (int32_t)(millis() - saveAt) >= 0) saveNow();
}

void bootConfig() {
  fsOk = LittleFS.begin(true);
  if (!fsOk) Serial.println("LittleFS nejde pripojit");
  String baked = BAKED_CONFIG;
  String file;
  bool has = fsOk && readFile(file);
  String bakedId = bakeOf(baked);
  String fileId = has ? bakeOf(file) : "";
  // Zapečený návrh přepíše uložený jen u vlastního sestavení (jiné bakeId než „default“).
  // Veřejná verze (web, OTA, make-release) má „default“ a návrh uživatele nesmí nikdy smazat —
  // dřív aktualizace na ní nahradila návrh výchozím včetně Wi‑Fi (ověřeno na ESP32-S3).
  bool replace = has && bakedId.length() > 0 && bakedId != "default" && bakedId != fileId;
  String use = (!has || replace) ? baked : file;
  String err;
  bool ok = parseConfig(use, gCfg, err);
  if (!ok) {
    Serial.println(err);
    ok = parseConfig(baked, gCfg, err);
  }
  if (!ok) {
    Serial.println(err);
    loadDefaults(gCfg);
  }
  if (!has || replace || !ok) saveNow();
  Serial.printf("prvku: %u\n", (unsigned)gCfg.blocks.size());
}
