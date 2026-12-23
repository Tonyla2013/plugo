#include "motion.h"

#include "config.h"

/* v3.1 — POHYB
 * Servo: poloha 0–100 % = úhel mezi angleMin a angleMax. Cíl je ruční poloha
 * (manualValue z karty), dokud ho automatizace nepřepíše. Pohyb je plynulý podle
 * rychlosti (°/s). Pulz 50 Hz z LEDC (14 bitů).
 * Roleta: dvě relé NAHORU (pin) a DOLŮ (pin2), nikdy obě najednou, při změně
 * směru 0,5 s pauza. Poloha 0 = zavřeno, 100 = otevřeno, odhaduje se z doby jízdy.
 * Na krajích jede o kus déle (doběh), ať je jisté, že dojela na koncák. Po startu
 * desky poloha známá není → první jízda vede nejdřív na kraj (kalibrace). */

struct MotionMem {
  String id;
  bool used = false;
  float pos = 0;          // aktuální poloha 0–100 %
  float target = 0;       // poslední cíl 0–100 %
  float ruleTarget = 0;
  bool ruleSet = false;   // automatizace v tomto ticku něco nastavila
  bool fresh = true;      // po startu: poloha = cíl (servo skočí, roleta nejede)
  uint32_t lastMs = 0;
  uint32_t reachedAt = 0;
  int ch = -1;            // kanál LEDC (servo, motor IN1/PWM)
  int ch2 = -1;           // motor: kanál IN2
  int pin = -1;
  int pin2 = -1;
  bool relaxed = false;
  int lastDuty = -1;
  // roleta
  int dir = 0;            // +1 nahoru, −1 dolů, 0 stojí
  uint32_t deadUntil = 0; // pauza mezi změnou směru
  bool known = false;     // poloha ověřená dojetím na kraj
  bool calibrating = false;
  float calTarget = 100;
  uint32_t overrunUntil = 0;
  bool endDone = true;
  bool frozen = false;    // STOP uprostřed automatizace — drž, dokud automatizace nechce něco jiného
  float frozenRule = -1;
  bool lastRuleSet = false;
  float lastRuleTarget = 0;
};

static const int kMem = 12;
static MotionMem mem[kMem];
static int chanFreq[8];

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static const Block *blockOf(const String &id) {
  for (auto &b : gCfg.blocks) if (b.id == id) return &b;
  return nullptr;
}
static Block *blockMut(const String &id) {
  for (auto &b : gCfg.blocks) if (b.id == id) return &b;
  return nullptr;
}

static MotionMem *memOf(const String &id, bool create) {
  for (auto &m : mem) if (m.used && m.id == id) return &m;
  if (!create) return nullptr;
  for (auto &m : mem) {
    if (m.used) continue;
    m = MotionMem();
    m.used = true;
    m.id = id;
    return &m;
  }
  return nullptr;
}

/** Kanál LEDC odshora (dole jsou stmívače). Dvojice kanálů sdílí časovač → stejná frekvence. */
static int allocChannel(int freq) {
  for (int c = 7; c >= 0; c--) {
    if (chanFreq[c]) continue;
    int pair = c ^ 1;
    if (chanFreq[pair] && chanFreq[pair] != freq) continue;
    chanFreq[c] = freq;
    return c;
  }
  return -1;
}

static int relayLevel(const Block &b, bool on) { return (on ^ b.activeLow) ? HIGH : LOW; }

/** Roleta: nejdřív vypni, co má být vypnuté, pak zapni — obě relé nikdy nesepnou současně. */
static void coverRelays(const Block &b, MotionMem &m, int dir) {
  if (b.pin < 0 || b.pin2 < 0) return;
  if (dir != 1) digitalWrite(b.pin, relayLevel(b, false));
  if (dir != -1) digitalWrite(b.pin2, relayLevel(b, false));
  if (dir == 1) digitalWrite(b.pin, relayLevel(b, true));
  if (dir == -1) digitalWrite(b.pin2, relayLevel(b, true));
  m.dir = dir;
}

void motionRebind(const int *ledcFreq8) {
  for (int c = 0; c < 8; c++) chanFreq[c] = ledcFreq8 ? ledcFreq8[c] : 0;
  // uvolni staré piny a zapomeň smazané prvky
  for (auto &m : mem) {
    if (!m.used) continue;
    if (m.ch >= 0 && m.pin >= 0) ledcDetachPin(m.pin);
    if (m.ch2 >= 0 && m.pin2 >= 0) ledcDetachPin(m.pin2);
    m.ch = -1;
    m.ch2 = -1;
    m.lastDuty = -1;
    const Block *b = blockOf(m.id);
    bool same = b && isMotionKind(b->kind) && b->pin == m.pin && b->pin2 == m.pin2;
    if (!same) {
      // odpoj staré relé rolety, ať nezůstane sepnuté
      if (m.pin2 >= 0) {
        if (m.pin >= 0) pinMode(m.pin, INPUT);
        pinMode(m.pin2, INPUT);
      }
      bool keepPos = b && isMotionKind(b->kind);
      float pos = m.pos;
      String id = m.id;
      m = MotionMem();
      if (keepPos) { m.used = true; m.id = id; m.pos = pos; }
    }
  }
  for (auto &b : gCfg.blocks) {
    if (!isMotionKind(b.kind) || b.pin < 0) continue;
    MotionMem *m = memOf(b.id, true);
    if (!m) continue;
    m->pin = b.pin;
    if (b.kind == Kind::Cover) {
      m->pin2 = b.pin2;
      if (b.pin2 < 0) continue;
      pinMode(b.pin, OUTPUT);
      pinMode(b.pin2, OUTPUT);
      int was = m->dir;
      coverRelays(b, *m, 0);
      if (was) m->deadUntil = millis() + 500;
      continue;
    }
    if (b.kind == Kind::Motor) {
      m->pin2 = b.pin2;
      if (b.pin2 < 0) continue;
      int f = b.freq > 0 ? b.freq : 1000;
      int c1 = allocChannel(f);
      if (c1 < 0 || ledcSetup(c1, f, 10) <= 0) {
        Serial.printf("Motor %s: neni volny PWM kanal\n", b.name.c_str());
        continue;
      }
      ledcAttachPin(b.pin, c1);
      ledcWrite(c1, 0);
      m->ch = c1;
      if (b.mode == "pwmdir") {
        pinMode(b.pin2, OUTPUT);
        digitalWrite(b.pin2, HIGH);
      } else {
        int c2 = allocChannel(f);
        if (c2 < 0 || ledcSetup(c2, f, 10) <= 0) {
          Serial.printf("Motor %s: neni druhy PWM kanal\n", b.name.c_str());
          ledcDetachPin(b.pin);
          m->ch = -1;
          continue;
        }
        ledcAttachPin(b.pin2, c2);
        ledcWrite(c2, 0);
        m->ch2 = c2;
      }
      m->lastDuty = 0;
      continue;
    }
    if (b.kind != Kind::Servo) continue;
    int ch = allocChannel(50);
    if (ch < 0) {
      Serial.printf("Servo %s: neni volny PWM kanal\n", b.name.c_str());
      continue;
    }
    if (ledcSetup(ch, 50, 14) <= 0) {
      chanFreq[ch] = 0;
      continue;
    }
    ledcAttachPin(b.pin, ch);
    m->ch = ch;
    m->relaxed = false;
  }
}

/* ---------- Servo ---------- */

static void servoWrite(const Block &b, MotionMem &m) {
  if (m.ch < 0) return;
  float span = b.angleMax - b.angleMin;
  float angle = b.angleMin + span * m.pos / 100.0f;
  float range = b.rangeDeg > 1 ? b.rangeDeg : 180;
  float us = b.usMin + (b.usMax - b.usMin) * angle / range;
  int duty = (int)(us * 16384.0f / 20000.0f + 0.5f);
  if (duty == m.lastDuty && !m.relaxed) return;
  m.lastDuty = duty;
  m.relaxed = false;
  ledcWrite(m.ch, duty);
}

static void servoStep(const Block &b, MotionMem &m, uint32_t now) {
  float dt = m.lastMs ? (now - m.lastMs) / 1000.0f : 0;
  m.lastMs = now;
  if (m.fresh) {
    m.pos = m.target;
    m.fresh = false;
  }
  float diff = m.target - m.pos;
  if (fabsf(diff) > 0.01f) {
    float span = fabsf(b.angleMax - b.angleMin);
    if (b.speed <= 0 || span < 1) m.pos = m.target;
    else {
      float maxPct = b.speed * dt / span * 100.0f;
      if (fabsf(diff) <= maxPct) m.pos = m.target;
      else m.pos += diff > 0 ? maxPct : -maxPct;
    }
    m.reachedAt = now;
    servoWrite(b, m);
    return;
  }
  m.pos = m.target;
  if (!m.relaxed) servoWrite(b, m);
  // „Uvolnit po dojetí“: po 1,5 s přestaň posílat pulzy — servo nebzučí a nehřeje se.
  if (b.relax && !m.relaxed && m.ch >= 0 && now - m.reachedAt > 1500) {
    ledcWrite(m.ch, 0);
    m.relaxed = true;
    m.lastDuty = -1;
  }
}

/* ---------- DC motor ----------
 * pos = skutečné otáčky −100…100 %, rozjezd podle b.travel (s na 0→100 %).
 * Při změně směru nejdřív zpomalí na nulu a 0,2 s počká — motor ani můstek nedostanou ránu. */
static void motorWrite(const Block &b, MotionMem &m) {
  if (m.ch < 0) return;
  float s = b.invert ? -m.pos : m.pos;
  int duty = (int)(fabsf(s) / 100.0f * 1023.0f + 0.5f);
  int code = s < 0 ? -duty : duty;
  if (code == m.lastDuty) return;
  m.lastDuty = code;
  if (b.mode == "pwmdir") {
    if (b.pin2 >= 0) digitalWrite(b.pin2, s < 0 ? LOW : HIGH);
    ledcWrite(m.ch, duty);
    return;
  }
  if (m.ch2 < 0) return;
  // nejdřív stáhni stranu, která má být nula
  if (s >= 0) { ledcWrite(m.ch2, 0); ledcWrite(m.ch, duty); }
  else { ledcWrite(m.ch, 0); ledcWrite(m.ch2, duty); }
}

static void motorStep(const Block &b, MotionMem &m, uint32_t now) {
  float dt = m.lastMs ? (now - m.lastMs) / 1000.0f : 0;
  m.lastMs = now;
  m.fresh = false;
  float goal = m.target;
  if (m.pos != 0 && goal != 0 && ((m.pos > 0) != (goal > 0))) goal = 0;
  if (m.pos == 0 && goal != 0 && (int32_t)(now - m.deadUntil) < 0) goal = 0;
  float was = m.pos;
  if (b.travel <= 0.05f) m.pos = goal;
  else {
    float step = 100.0f / b.travel * dt;
    float d = goal - m.pos;
    m.pos = fabsf(d) <= step ? goal : m.pos + (d > 0 ? step : -step);
  }
  if (was != 0 && m.pos == 0) m.deadUntil = now + 200;
  motorWrite(b, m);
}

/* ---------- Roleta ---------- */

static void coverStep(const Block &b, MotionMem &m, uint32_t now) {
  float dt = m.lastMs ? (now - m.lastMs) / 1000.0f : 0;
  m.lastMs = now;
  if (b.pin < 0 || b.pin2 < 0) return;
  float travel = b.travel >= 1 ? b.travel : 20;
  if (m.fresh) {
    // po startu desky: věř poslední ruční poloze, ale neber ji jako ověřenou
    m.pos = m.target;
    m.fresh = false;
    m.known = false;
    m.endDone = true;
  }
  if (m.dir) m.pos = clampf(m.pos + m.dir * dt / travel * 100.0f, 0, 100);
  float eff = m.calibrating ? m.calTarget : m.target;
  bool toEnd = eff <= 0.01f || eff >= 99.99f;
  int want = 0;
  if (fabsf(eff - m.pos) > 0.5f) {
    want = eff > m.pos ? 1 : -1;
  } else if (toEnd && !m.endDone) {
    // doběh na kraji: ještě kus jeď, ať roleta jistě dosedne na koncový spínač
    uint32_t over = (uint32_t)(travel * 100.0f);  // 10 % doby jízdy
    if (over < 1000) over = 1000;
    if (!m.overrunUntil) m.overrunUntil = now + over;
    if ((int32_t)(now - m.overrunUntil) < 0) want = eff > 50 ? 1 : -1;
    else {
      m.endDone = true;
      m.overrunUntil = 0;
      m.known = true;
      if (m.calibrating) {
        m.calibrating = false;
        m.endDone = fabsf(m.target - m.pos) <= 0.5f;
      }
    }
  }
  if (want != m.dir) {
    if (m.dir != 0) {
      coverRelays(b, m, 0);
      m.deadUntil = now + 500;
    }
    if (want != 0 && (int32_t)(now - m.deadUntil) >= 0) coverRelays(b, m, want);
  }
}

/** Nový cíl rolety: když poloha není ověřená, nejdřív kalibrační jízda na kraj. */
static void coverNewTarget(MotionMem &m, float want) {
  m.endDone = false;
  m.overrunUntil = 0;
  if (!m.known && !m.calibrating) {
    m.calibrating = true;
    m.calTarget = want >= 50 ? 100 : 0;
    m.pos = 100 - m.calTarget;  // počítej s celou dráhou, ať jistě dojede
  }
}

void motionFast(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 10) return;
  last = now;
  buzzFast(now);
  for (auto &b : gCfg.blocks) {
    if (!isMotionKind(b.kind)) continue;
    MotionMem *m = memOf(b.id, false);
    if (!m) continue;
    if (b.kind == Kind::Servo) servoStep(b, *m, now);
    else if (b.kind == Kind::Cover) coverStep(b, *m, now);
    else if (b.kind == Kind::Motor) motorStep(b, *m, now);
  }
}

/* ---------- Impulz (cvaknutí relé) ---------- */
struct PulseMem {
  String id;
  bool req = false;
  bool prevReq = false;
  bool active = false;
  uint32_t until = 0;
};
static PulseMem pulses[8];
bool buzzTest(const String &id);
void buzzFast(uint32_t now);

static PulseMem *pulseOf(const String &id, bool create) {
  for (auto &p : pulses) if (p.id.length() && p.id == id) return &p;
  if (!create) return nullptr;
  for (auto &p : pulses) {
    if (p.id.length() && blockOf(p.id)) continue;
    p = PulseMem();
    p.id = id;
    return &p;
  }
  return nullptr;
}

static void pulseStart(PulseMem &p, int ms, uint32_t now) {
  p.active = true;
  p.until = now + (uint32_t)(ms > 0 ? ms : 500);
}

void motionPulseRequest(const String &id) {
  PulseMem *p = pulseOf(id, true);
  if (p) p->req = true;
}

bool motionPulseActive(const String &id) {
  PulseMem *p = pulseOf(id, false);
  if (!p || !p->active) return false;
  if ((int32_t)(millis() - p->until) >= 0) p->active = false;
  return p->active;
}

/* ---------- Po automatizacích: rozhodni cíle ---------- */

void motionTick(uint32_t now) {
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::DigitalOut || b.pulseMs <= 0) continue;
    PulseMem *p = pulseOf(b.id, true);
    if (!p) continue;
    // automatizace drží „zapni“ celou dobu, co platí → cvakni jen jednou na začátku
    if (p->req && !p->prevReq && !p->active) pulseStart(*p, b.pulseMs, now);
    p->prevReq = p->req;
    p->req = false;
  }
  for (auto &b : gCfg.blocks) {
    if (!isMotionKind(b.kind)) continue;
    MotionMem *m = memOf(b.id, true);
    if (!m) continue;
    bool rule = m->ruleSet;
    float ruleT = m->ruleTarget;
    m->ruleSet = false;
    m->lastRuleSet = rule;
    m->lastRuleTarget = ruleT;
    if (m->frozen) {
      // po STOP drž, dokud automatizace nechce něco nového (nebo nepřestane)
      if (rule && fabsf(ruleT - m->frozenRule) < 0.01f) continue;
      m->frozen = false;
    }
    float want = clampf(rule ? ruleT : b.manualValue, b.kind == Kind::Motor ? -100 : 0, 100);
    if (fabsf(want - m->target) > 0.01f) {
      m->reachedAt = now;
      bool end = want <= 0.01f || want >= 99.99f;
      if (b.kind == Kind::Cover && (end || fabsf(want - m->pos) > 0.5f)) coverNewTarget(*m, want);
    }
    m->target = want;
  }
}

void motionAction(const Block &b, const Act &a) {
  if (a.act == "own") return;
  MotionMem *m = memOf(b.id, true);
  if (!m) return;
  if (a.act == "pwm") m->ruleTarget = clampf(a.value, b.kind == Kind::Motor ? -100 : 0, 100);
  else if (a.act == "on") m->ruleTarget = 100;
  else if (a.act == "off") m->ruleTarget = 0;
  else return;
  m->ruleSet = true;
}

float motionPos(const String &id) {
  MotionMem *m = memOf(id, false);
  return m ? m->pos : 0;
}

float motionTarget(const String &id) {
  MotionMem *m = memOf(id, false);
  return m ? m->target : 0;
}

bool motionMoving(const String &id) {
  MotionMem *m = memOf(id, false);
  if (!m) return false;
  const Block *b = blockOf(id);
  if (b && b->kind == Kind::Cover) return m->dir != 0;
  if (b && b->kind == Kind::Motor) return m->pos != 0;
  return fabsf(m->target - m->pos) > 0.05f;
}

bool motionCommand(const String &id, const String &cmd, float value, String &err) {
  Block *b = blockMut(id);
  if (!b) {
    err = "Neznámý prvek.";
    return false;
  }
  if (b->kind == Kind::DigitalOut && cmd == "pulse") {
    if (b->pulseMs <= 0) {
      err = "Spínač není nastavený na impulz.";
      return false;
    }
    PulseMem *p = pulseOf(b->id, true);
    if (!p) {
      err = "Moc impulzních spínačů najednou.";
      return false;
    }
    pulseStart(*p, b->pulseMs, millis());
    return true;
  }
  if (b->kind == Kind::Buzzer && (cmd == "beep" || cmd == "pulse")) {
    if (!buzzTest(b->id)) {
      err = "Moc bzučáků najednou.";
      return false;
    }
    return true;
  }
  if (isMotionKind(b->kind)) {
    MotionMem *m = memOf(b->id, true);
    if (!m) {
      err = "Moc pohyblivých prvků.";
      return false;
    }
    if (cmd == "goto" || cmd == "open" || cmd == "close") {
      float v = cmd == "open" ? 100 : cmd == "close" ? 0 : clampf(value, b->kind == Kind::Motor ? -100 : 0, 100);
      b->manualValue = v;
      m->frozen = false;
      requestSave();
      return true;
    }
    if (cmd == "stop" && b->kind == Kind::Motor) {
      b->manualValue = 0;
      m->frozen = m->lastRuleSet;
      m->frozenRule = m->lastRuleTarget;
      requestSave();
      return true;
    }
    if (cmd == "stop") {
      float here = roundf(m->pos);
      b->manualValue = here;
      m->target = here;
      m->endDone = true;
      m->overrunUntil = 0;
      if (m->calibrating) m->calibrating = false;
      if (m->lastRuleSet) {
        m->frozen = true;
        m->frozenRule = m->lastRuleTarget;
      }
      requestSave();
      return true;
    }
  }
  err = "Tenhle prvek příkaz nezná.";
  return false;
}

/* ---------- Bzučák ----------
 * Aktivní bzučák pípá sám (stačí HIGH), pasivní potřebuje tón (LEDC, frekvence b.freq).
 * Melodie (b.mode): pip, pip2, pip3, dingdong — automatizace je zahraje jednou na náběžné
 * hraně; alarm a trvale hrají, dokud automatizace platí. Tlačítko „Zkusit“ = jednou / 3 s. */
struct Seg { uint16_t ms; uint8_t tone; };  // tone: 0 ticho, 1 základní, 2 vyšší (×1,25)
static const Seg kPip[] = {{150, 1}};
static const Seg kPip2[] = {{110, 1}, {110, 0}, {110, 1}};
static const Seg kPip3[] = {{100, 1}, {100, 0}, {100, 1}, {100, 0}, {100, 1}};
static const Seg kDing[] = {{380, 2}, {40, 0}, {550, 1}};
static const Seg kAlarm[] = {{250, 2}, {250, 0}, {250, 1}, {250, 0}};

static const Seg *buzzPattern(const String &mode, int &n, bool &loop) {
  loop = false;
  if (mode == "pip2") { n = 3; return kPip2; }
  if (mode == "pip3") { n = 5; return kPip3; }
  if (mode == "dingdong") { n = 3; return kDing; }
  if (mode == "alarm") { n = 4; loop = true; return kAlarm; }
  if (mode == "trvale") { n = 1; loop = true; return kPip; }
  n = 1;
  return kPip;
}

struct BuzzMem {
  String id;
  bool req = false, prevReq = false;
  bool playing = false;
  bool held = false;       // smyčka hraje, dokud platí automatizace
  uint32_t start = 0;
  uint32_t testUntil = 0;  // „Zkusit“ u smyčky: hraj 3 s
  int ch = -1, pin = -1;
  int lastTone = -1;
};
static BuzzMem buzz[4];

static BuzzMem *buzzOf(const String &id, bool create) {
  for (auto &z : buzz) if (z.id.length() && z.id == id) return &z;
  if (!create) return nullptr;
  for (auto &z : buzz) {
    if (z.id.length() && blockOf(z.id)) continue;
    z = BuzzMem();
    z.id = id;
    return &z;
  }
  return nullptr;
}

static void buzzOut(const Block &b, BuzzMem &z, int tone) {
  if (tone == z.lastTone) return;
  z.lastTone = tone;
  if (b.pin < 0) return;
  if (b.passive) {
    if (z.ch < 0) return;
    if (tone) ledcWriteTone(z.ch, tone == 2 ? b.freq * 5 / 4 : b.freq);
    else ledcWrite(z.ch, 0);
  } else {
    digitalWrite(b.pin, tone ? HIGH : LOW);
  }
}

void buzzRebind() {
  for (auto &z : buzz) {
    if (!z.id.length()) continue;
    const Block *b = blockOf(z.id);
    if (z.pin >= 0 && (!b || b->kind != Kind::Buzzer || b->pin != z.pin || z.ch >= 0)) {
      if (z.ch >= 0) ledcDetachPin(z.pin);
      pinMode(z.pin, INPUT);
    }
    z.ch = -1;
    z.pin = -1;
    z.lastTone = -1;
    if (!b || b->kind != Kind::Buzzer) z = BuzzMem();
  }
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Buzzer || b.pin < 0) continue;
    BuzzMem *z = buzzOf(b.id, true);
    if (!z) continue;
    z->pin = b.pin;
    if (!b.passive) {
      pinMode(b.pin, OUTPUT);
      digitalWrite(b.pin, LOW);
      continue;
    }
    // tón mění frekvenci časovače → potřebuje celou dvojici kanálů pro sebe
    int ch = -1;
    for (int c = 6; c >= 0; c -= 2) {
      if (chanFreq[c] || chanFreq[c + 1]) continue;
      chanFreq[c] = chanFreq[c + 1] = b.freq;
      ch = c;
      break;
    }
    if (ch < 0) {
      Serial.printf("Bzucak %s: neni volny PWM casovac\n", b.name.c_str());
      continue;
    }
    ledcSetup(ch, b.freq, 10);
    ledcAttachPin(b.pin, ch);
    ledcWrite(ch, 0);
    z->ch = ch;
  }
}

static void buzzStep(const Block &b, BuzzMem &z, uint32_t now) {
  int n;
  bool loop;
  const Seg *p = buzzPattern(b.mode, n, loop);
  if (!z.playing) {
    buzzOut(b, z, 0);
    return;
  }
  if (loop && !z.held && (int32_t)(now - z.testUntil) >= 0) {
    z.playing = false;
    buzzOut(b, z, 0);
    return;
  }
  uint32_t total = 0;
  for (int i = 0; i < n; i++) total += p[i].ms;
  uint32_t t = now - z.start;
  if (loop) t %= total;
  else if (t >= total) {
    z.playing = false;
    buzzOut(b, z, 0);
    return;
  }
  int tone = 0;
  for (int i = 0; i < n; i++) {
    if (t < p[i].ms) { tone = p[i].tone; break; }
    t -= p[i].ms;
  }
  buzzOut(b, z, tone);
}

void buzzFast(uint32_t now) {
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Buzzer) continue;
    BuzzMem *z = buzzOf(b.id, false);
    if (z) buzzStep(b, *z, now);
  }
}

void buzzTick(uint32_t now) {
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Buzzer) continue;
    BuzzMem *z = buzzOf(b.id, true);
    if (!z) continue;
    int n;
    bool loop;
    buzzPattern(b.mode, n, loop);
    if (loop) {
      if (z->req && !z->held) { z->playing = true; z->start = now; }
      z->held = z->req;
    } else if (z->req && !z->prevReq) {
      z->playing = true;
      z->start = now;
    }
    z->prevReq = z->req;
    z->req = false;
  }
}

void buzzRequest(const String &id) {
  BuzzMem *z = buzzOf(id, true);
  if (z) z->req = true;
}

bool buzzActive(const String &id) {
  BuzzMem *z = buzzOf(id, false);
  return z && z->playing;
}

bool buzzTest(const String &id) {
  BuzzMem *z = buzzOf(id, true);
  if (!z) return false;
  z->playing = true;
  z->start = millis();
  z->testUntil = millis() + 3000;
  return true;
}
