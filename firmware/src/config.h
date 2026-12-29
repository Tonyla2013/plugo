#pragma once

#include <Arduino.h>
#include <vector>

enum class Kind : uint8_t {
  PwmCurve,
  PwmMap,
  PwmGroup,
  BoardRgb,
  PixelStrip,
  DigitalOut,
  DigitalSchedule,
  Schedule,
  Temperature,
  Thermostat,
  Sensor,
  BinarySensor,
  Ads1115,
  AnalogMux,
  AnalogChannel,
  Display,
  Rule,
  I2cExpander,
  I2cBus,
  OneWireBus,
  SpiBus,
  Doser,
  Notify,  // v3: zpráva na mobil
  Servo,    // v3.1: servo motor (poloha 0–100 % mezi mezními úhly)
  Cover,    // v3.1: roleta / žaluzie — relé NAHORU (pin) a DOLŮ (pin2), poloha 0–100 %
  Buzzer,   // v3.1: bzučák — aktivní (HIGH = píská) nebo pasivní (tón freq Hz), melodie v mode
  Motor,    // v3.1: DC motor přes H-můstek — otáčky −100…100 %, mode in1in2 / pwmdir
  Stepper   // v3.1: krokový motor — STEP (pin), DIR (pin2), EN (pin3), koncák nuly (pin4)
};

/** v3.1: druhy, které řídí motion.cpp (servo, roleta, motor, krokový motor…). */
inline bool isMotionKind(Kind k) { return k == Kind::Servo || k == Kind::Cover || k == Kind::Motor || k == Kind::Stepper; }

struct Panel {
  String id;
  String name;
  std::vector<String> blockIds;
};

struct Cond {
  String id;
  String op;
  float value;
  bool neg;
};

struct Act {
  String id;
  String act;
  float value;
  float doseMl;
  int rgbR;
  int rgbG;
  int rgbB;
  int rgbAddr;
  String rgbEffect;
  int rgbBlinkMs;
  bool rgbAll;
  Act() : value(0), doseMl(0), rgbR(64), rgbG(128), rgbB(255), rgbAddr(0), rgbEffect(""), rgbBlinkMs(500), rgbAll(false) {}
};

struct Point {
  int t;
  float v;
};

struct Window {
  int start;
  int end;
};

struct Step {
  String join;
  String layoutJson;
  std::vector<Cond> when;
  std::vector<Cond> reset;
  std::vector<Act> thenDo;
  std::vector<Act> elseDo;
};

struct GNode {
  String id;
  String kind;
  String join;
  String cardId;
  String op;
  String act;
  float value;
  float value2;
  float doseMl;
  bool neg;
  int x;
  int y;
  int rgbR;
  int rgbG;
  int rgbB;
  int rgbAddr;
  String rgbEffect;
  int rgbBlinkMs;
  bool rgbAll;
  GNode() : value(0), value2(0), neg(false), x(0), y(0), rgbR(64), rgbG(128), rgbB(255), rgbAddr(0), rgbEffect(""), rgbBlinkMs(500), rgbAll(false) {}
};

struct GEdge {
  String id;
  String from;
  String fromPort;
  String to;
  String toPort;
};

struct Block {
  Block();
  String id;
  String name;
  Kind kind;
  String appearance;
  bool pinned;
  bool bootOff = false;
  bool feedPause = false;  // při „Krmení“ zastavit (filtr, proudové čerpadlo…)
  int dayMaxMin = 0;       // spínač: nejvýš N minut chodu za den (0 = bez limitu)
  String calAt;            // čidlo: datum poslední kalibrace „RRRR-MM-DD“ (jen pro stránku)  // po zapnutí/restartu desky začni vypnuto (ruční zapnutí se nepamatuje)
  int order;
  int x;
  int y;
  int w;
  int h;
  int pin;
  int pin2;
  int freq;
  bool invert;
  bool manual;
  float manualValue;
  bool on;
  bool activeLow;
  String source;
  float offset;
  String metric;
  String place;
  String nTarget;   // v3 notify: ntfy téma / Telegram chat id / URL webhooku
  String nToken;    // v3 notify: Telegram token bota / vlastní ntfy server
  String nText;     // v3 notify: text zprávy s {nazev} {hodnota} {cas}
  int nCooldown;    // v3 notify: minut mezi zprávami  // v3: kde čidlo je (room/aquarium/outdoor/plant) — pro verdikt v UI
  float v4;
  float v7;
  float scale;
  float kh;
  String input;
  String mode;
  uint16_t irAddr = 0;  // IR vysílač: adresa NEC
  uint8_t irCmd = 0;    // IR vysílač: kód tlačítka
  float target;
  float hysteresis;
  float tmin;
  float tmax;
  float inMin;
  float inMax;
  float outMin;
  float outMax;
  int rgbR;
  int rgbG;
  int rgbB;
  int rgbBrightness;
  String rgbEffect;
  int rgbBlinkMs;
  int pixelCount;
  int pixelIndex;
  bool rgbAll;
  std::vector<Point> points;
  std::vector<Window> windows;
  String join;
  std::vector<Cond> when;
  std::vector<Cond> reset;
  std::vector<Act> thenDo;
  std::vector<Act> elseDo;
  std::vector<Step> steps;
  std::vector<GNode> gNodes;
  std::vector<GEdge> gEdges;
  std::vector<String> members;
  String expanderId;
  String busId;
  int channel;
  int weekdays;
  int fadeMs;
  int fadeStep;
  int fadeStepMs;
  float lat;
  float lon;
  bool daylight;
  // v3.1 pohyb (motion.cpp)
  int pin3;          // krokový motor: EN; enkodér: tlačítko
  int pin4;          // krokový motor: koncový spínač
  float angleMin;    // servo: mezní úhel dole (°)
  float angleMax;    // servo: mezní úhel nahoře (°)
  float rangeDeg;    // servo: celý rozsah serva (180 / 270)
  int usMin;         // servo: délka pulzu pro 0° (µs)
  int usMax;         // servo: délka pulzu pro celý rozsah (µs)
  float speed;       // servo °/s (0 = hned)
  bool relax;        // servo: po dojetí přestat posílat pulzy (nebzučí)
  float travel;      // roleta: doba jízdy zdola nahoru (s); motor: rozjezd 0→100 % (s)
  bool passive;      // bzučák: pasivní (umí tóny)
  int stepCount;     // krokový motor: kroků na celou dráhu (0→100 %)
  float accel;       // krokový motor: zrychlení (kroků/s²); speed = max kroků/s
  int pulseMs;       // spínač: >0 = impulz (cvaknutí) této délky místo trvalého zapnutí
  int autoOffSec;    // spínač: >0 = po zapnutí se sám vypne za N s (1 s až 24 h)
  String also;       // čidlo: karta ukazuje i hodnotu tohoto čidla (jen pro editor)
  int logEvery;      // v3.3 čidlo: ukládat záznam každých N s (0 = neukládat)
  int logKeep;       // v3.3 čidlo: držet záznam N dní (starší se přepisují)
  String layoutJson;
  String remote;   // ESP-NOW čidlo: „AA:BB:CC:DD:EE:FF/idKarty“ jiné desky (espnow_link.cpp)
  String bleAddr;  // BLE čidlo: adresa „A4:C1:38:12:34:56“ (ble_sensors.cpp)
  String uxJson;  // v3: data jen pro UI (věta automatizace…), deska je jen uloží a vrátí
};

// Připomínka údržby („vyměnit filtr každých 30 dní“) — hlídá ji stránka, deska ji jen uloží.
struct Reminder {
  String id;
  String text;
  int days = 30;
  String last;  // „RRRR-MM-DD“, kdy bylo naposledy hotovo
};

struct AppConfig {
  String bakeId;
  String ssid;
  String pass;
  bool wifiStatic;
  String wifiIp;
  String wifiGateway;
  String wifiMask;
  String wifiDns;
  String apPass;
  String pinHash;  // v3.3.3 zámek PINem: "sůl:sha256" (prázdné = bez PINu); stránce se nikdy neposílá  // v3.3.1 heslo vlastní sítě desky (8–63 znaků); prázdné = heslo domácí Wi‑Fi
  bool mqttEnabled = false;
  String mqttHost;
  int mqttPort = 1883;
  String mqttUser;
  String mqttPass;
  String mqttPrefix;
  String storage;      // „noota“ = návrh chce rozdělení bez zálohy programu (víc místa); jen pro instalátor a editor
  bool espnowShare;    // posílat hodnoty čidel jiným deskám přes ESP-NOW
  String espnowName;   // jméno desky pro ostatní (prázdné = Plugo-XXXX)
  String espnowGroup;  // skupina: desky s jinou skupinou se navzájem ignorují
  int feedMin = 10;    // jak dlouho trvá „Krmení“ (min)
  String tz;           // časové pásmo (POSIX TZ), prázdné = středoevropský čas
  std::vector<Reminder> reminders;
  std::vector<Block> blocks;
  std::vector<Panel> panels;
  String activePanel;
};

extern AppConfig gCfg;

void bootConfig();
void requestSave();
void cancelSave();
void saveNow();
void storeLoop();
bool parseConfig(const String &json, AppConfig &cfg, String &err);
/** hideSecrets: bez hesel Wi‑Fi a MQTT (pro stránku); do souboru se ukládají celá. */
String configToJson(const AppConfig &cfg, bool hideSecrets = false);
const char *kindName(Kind kind);

// v3: pomocníci pro druhy čidel (config.cpp).
bool sensorIsI2c(const String &s);
bool sensorIsDual(const String &s);
bool sensorIsDistance(const String &s);  // VL53L0X/L1X, HC-SR04 — kalibrace mode/inMin/inMax

// Termín „do kdy“ (0 = žádný). Po uplynutí se vynuluje — jinak by se po ~24,8 dnech
// rozdíl přetočil a termín by znovu „platil“ (zaseknuté motory, BLE/ESP-NOW sken napořád).
static inline bool untilPending(uint32_t &until, uint32_t now) {
  if (!until) return false;
  if ((int32_t)(now - until) >= 0) { until = 0; return false; }
  return true;
}

#include <driver/gpio.h>
// Výstup s výchozí úrovní: úroveň se nastaví DŘÍV, než se pin přepne na výstup.
// Dřív pinMode(OUTPUT) → na chvíli LOW → relé s „aktivní v LOW“ cvaklo (u rolety obě naráz).
static inline void outPinInit(int pin, int level) {
  gpio_set_level((gpio_num_t)pin, level ? 1 : 0);
  pinMode(pin, OUTPUT);
  digitalWrite(pin, level ? HIGH : LOW);
}
