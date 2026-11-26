#pragma once

#include <Arduino.h>
#include <vector>

enum class Kind : uint8_t {
  PwmCurve,
  PwmMap,
  DigitalOut,
  DigitalSchedule,
  Temperature,
  Thermostat,
  Sensor,
  Display,
  Rule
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
};

struct Point {
  int t;
  float v;
};

struct Window {
  int start;
  int end;
};

struct Block {
  Block();
  String id;
  String name;
  Kind kind;
  String appearance;
  bool pinned;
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
  float v4;
  float v7;
  float scale;
  float kh;
  String input;
  String mode;
  float target;
  float hysteresis;
  float tmin;
  float tmax;
  float inMin;
  float inMax;
  float outMin;
  float outMax;
  std::vector<Point> points;
  std::vector<Window> windows;
  String join;
  std::vector<Cond> when;
  std::vector<Cond> reset;
  std::vector<Act> thenDo;
  std::vector<Act> elseDo;
};

struct AppConfig {
  String bakeId;
  String ssid;
  String pass;
  std::vector<Block> blocks;
};

extern AppConfig gCfg;

void bootConfig();
void requestSave();
void cancelSave();
void saveNow();
void storeLoop();
bool parseConfig(const String &json, AppConfig &cfg, String &err);
String configToJson(const AppConfig &cfg);
const char *kindName(Kind kind);
