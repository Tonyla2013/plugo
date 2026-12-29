#include "motion.h"
#include "lang.h"

#include "config.h"
#include "board.h"
#include "pwm_compat.h"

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
  bool decided = false;   // motionTick už určil první cíl — do té doby se nehýbe (dřív cíl 0 → servo skočilo na 0 %, roleta jela)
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
static int chanFreq[16];
static int chanCount = 8;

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

/* ---------- Servo ----------
 * Plynulý pohyb počítá vlastní úloha každých 10 ms — hlavní smyčka se zdrží čtením čidel
 * (I2C, desítky ms) a servo by pak jelo trhaně. Úloha pracuje jen s kopií (ServoRt),
 * nikdy nesahá do gCfg; přístup hlídá zámek servoLock. */
struct ServoRt {
  bool used = false;
  String id;  // jen pro hlavní smyčku (úloha ho nečte)
  int ch = -1;
  float angleMin = 0, angleMax = 180, rangeDeg = 180, usMin = 500, usMax = 2500, speed = 0;
  bool relax = false;
  float target = 0;
  float pos = 0;
  bool fresh = true;
  bool relaxed = false;
  int lastDuty = -1;
  uint32_t lastMs = 0;
  uint32_t reachedAt = 0;
};
static ServoRt srt[kMem];
static SemaphoreHandle_t servoLock = nullptr;
static TaskHandle_t servoTask = nullptr;

static void servoRtWrite(ServoRt &s) {
  if (s.ch < 0) return;
  float span = s.angleMax - s.angleMin;
  float angle = s.angleMin + span * s.pos / 100.0f;
  float range = s.rangeDeg > 1 ? s.rangeDeg : 180;
  float us = s.usMin + (s.usMax - s.usMin) * angle / range;
  int duty = (int)(us * 16384.0f / 20000.0f + 0.5f);
  if (duty == s.lastDuty && !s.relaxed) return;
  s.lastDuty = duty;
  s.relaxed = false;
  pwmWrite(s.ch, duty);
}

static void servoRtStep(ServoRt &s, uint32_t now) {
  float dt = s.lastMs ? (now - s.lastMs) / 1000.0f : 0;
  s.lastMs = now;
  if (s.fresh) {
    s.pos = s.target;
    s.fresh = false;
    s.reachedAt = now;  // „uvolnit po dojetí“ až za 1,5 s — dřív hned po startu, servo nestihlo dojet
  }
  float diff = s.target - s.pos;
  if (fabsf(diff) > 0.01f) {
    float span = fabsf(s.angleMax - s.angleMin);
    if (s.speed <= 0 || span < 1) s.pos = s.target;
    else {
      float maxPct = s.speed * dt / span * 100.0f;
      if (fabsf(diff) <= maxPct) s.pos = s.target;
      else s.pos += diff > 0 ? maxPct : -maxPct;
    }
    s.reachedAt = now;
    servoRtWrite(s);
    return;
  }
  s.pos = s.target;
  if (!s.relaxed) servoRtWrite(s);
  // „Uvolnit po dojetí“: po 1,5 s přestaň posílat pulzy — servo nebzučí a nehřeje se.
  if (s.relax && !s.relaxed && s.ch >= 0 && now - s.reachedAt > 1500) {
    pwmWrite(s.ch, 0);
    s.relaxed = true;
    s.lastDuty = -1;
  }
}

static void servoTaskFn(void *) {
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    if (xSemaphoreTake(servoLock, pdMS_TO_TICKS(50)) != pdTRUE) continue;
    uint32_t now = millis();
    for (auto &s : srt) if (s.used && s.ch >= 0) servoRtStep(s, now);
    xSemaphoreGive(servoLock);
  }
}

static void servoLockTake() {
  if (!servoLock) servoLock = xSemaphoreCreateMutex();
  xSemaphoreTake(servoLock, portMAX_DELAY);
}
static void servoLockGive() { xSemaphoreGive(servoLock); }

/** Hlavní smyčka → úloha: aktuální nastavení a cíl; zpět skutečná poloha (pro web a displej). */
static void servoSync(const Block &b, MotionMem &m) {
  int i = &m - mem;
  if (i < 0 || i >= kMem) return;
  if (!servoTask) {
    servoLockTake();
    servoLockGive();
    // stejné jádro jako hlavní smyčka, vyšší priorita → přeruší ji i uprostřed čtení čidel
    xTaskCreatePinnedToCore(servoTaskFn, "servo", 3072, nullptr, 3, &servoTask, ARDUINO_RUNNING_CORE);
  }
  servoLockTake();
  ServoRt &s = srt[i];
  if (!s.used || s.id != m.id) {
    s = ServoRt();
    s.used = true;
    s.id = m.id;
    s.pos = m.pos;
    s.fresh = m.fresh;
  }
  s.ch = m.ch;
  s.angleMin = b.angleMin;
  s.angleMax = b.angleMax;
  s.rangeDeg = b.rangeDeg;
  s.usMin = b.usMin;
  s.usMax = b.usMax;
  s.speed = b.speed;
  s.relax = b.relax;
  if (fabsf(s.target - m.target) > 0.01f) s.reachedAt = millis();
  s.target = m.target;
  m.pos = s.pos;
  m.fresh = s.fresh;
  servoLockGive();
}

/** Kanál LEDC odshora (dole jsou stmívače). Dvojice kanálů sdílí časovač → stejná frekvence. */
static int allocChannel(int freq) {
  for (int c = chanCount - 1; c >= 0; c--) {
    if (chanFreq[c]) continue;
    int pair = c ^ 1;
    if (chanFreq[pair] && chanFreq[pair] != freq) continue;
    chanFreq[c] = freq;
    return c;
  }
  return -1;
}

static void motionRebindLocked(const int *ledcFreq8);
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

static bool servosHeld = false;
void motionHold() {
  // servo úloha nesmí psát do kanálů, které se teď přepojují — drží se po celou přestavbu
  // (dřív až od motionRebind, takže mezi připojením stmívačů a servy mohla psát do cizího kanálu)
  if (servosHeld) return;
  servoLockTake();
  servosHeld = true;
  for (int i = 0; i < kMem; i++) {
    srt[i].ch = -1;
    if (srt[i].used && mem[i].used && srt[i].id == mem[i].id) mem[i].pos = srt[i].pos;
  }
}
void motionRebind(const int *ledcFreq8) {
  motionHold();
  motionRebindLocked(ledcFreq8);
  servosHeld = false;
  servoLockGive();
}

static void motionRebindLocked(const int *ledcFreq8) {
  chanCount = boardLedcChannels();
  if (chanCount > 16) chanCount = 16;
  for (int c = 0; c < 16; c++) chanFreq[c] = (ledcFreq8 && c < chanCount) ? ledcFreq8[c] : (c < chanCount ? 0 : -1);
  // uvolni staré piny a zapomeň smazané prvky
  for (auto &m : mem) {
    if (!m.used) continue;
    if (m.ch >= 0 && m.pin >= 0) pwmDetach(m.pin);
    if (m.ch2 >= 0 && m.pin2 >= 0) pwmDetach(m.pin2);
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
      outPinInit(b.pin, relayLevel(b, false));
      outPinInit(b.pin2, relayLevel(b, false));
      int was = m->dir;
      coverRelays(b, *m, 0);
      if (was) m->deadUntil = (millis() + 500) | 1;
      continue;
    }
    if (b.kind == Kind::Motor) {
      m->pin2 = b.pin2;
      if (b.pin2 < 0) continue;
      int f = b.freq > 0 ? b.freq : 1000;
      int c1 = allocChannel(f);
      if (c1 < 0 || pwmSetup(c1, f, 10) <= 0 || !pwmAttach(b.pin, c1)) {
        Serial.printf("Motor %s: neni volny PWM kanal\n", b.name.c_str());
        continue;
      }
      pwmWrite(c1, 0);
      m->ch = c1;
      if (b.mode == "pwmdir") {
        pinMode(b.pin2, OUTPUT);
        digitalWrite(b.pin2, HIGH);
      } else {
        int c2 = allocChannel(f);
        if (c2 < 0 || pwmSetup(c2, f, 10) <= 0 || !pwmAttach(b.pin2, c2)) {
          Serial.printf("Motor %s: neni druhy PWM kanal\n", b.name.c_str());
          pwmDetach(b.pin);
          m->ch = -1;
          continue;
        }
        pwmWrite(c2, 0);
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
    if (pwmSetup(ch, 50, 14) <= 0 || !pwmAttach(b.pin, ch)) {
      chanFreq[ch] = 0;
      continue;
    }
    m->ch = ch;
    m->relaxed = false;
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
    pwmWrite(m.ch, duty);
    return;
  }
  if (m.ch2 < 0) return;
  // nejdřív stáhni stranu, která má být nula
  if (s >= 0) { pwmWrite(m.ch2, 0); pwmWrite(m.ch, duty); }
  else { pwmWrite(m.ch, 0); pwmWrite(m.ch2, duty); }
}

static void motorStep(const Block &b, MotionMem &m, uint32_t now) {
  float dt = m.lastMs ? (now - m.lastMs) / 1000.0f : 0;
  m.lastMs = now;
  m.fresh = false;
  float goal = m.target;
  if (m.pos != 0 && goal != 0 && ((m.pos > 0) != (goal > 0))) goal = 0;
  if (m.pos == 0 && goal != 0 && untilPending(m.deadUntil, now)) goal = 0;
  float was = m.pos;
  if (b.travel <= 0.05f) m.pos = goal;
  else {
    float step = 100.0f / b.travel * dt;
    float d = goal - m.pos;
    m.pos = fabsf(d) <= step ? goal : m.pos + (d > 0 ? step : -step);
  }
  if (was != 0 && m.pos == 0) m.deadUntil = (now + 200) | 1;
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
      m.deadUntil = (now + 500) | 1;
    }
    if (want != 0 && !untilPending(m.deadUntil, now)) coverRelays(b, m, want);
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

static void stepperStep(const Block &b, MotionMem &m, uint32_t now);

void motionFast(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 10) return;
  last = now;
  buzzFast(now);
  for (auto &b : gCfg.blocks) {
    if (!isMotionKind(b.kind)) continue;
    MotionMem *m = memOf(b.id, false);
    if (!m || !m->decided) continue;
    if (b.kind == Kind::Servo) servoSync(b, *m);
    else if (b.kind == Kind::Cover) coverStep(b, *m, now);
    else if (b.kind == Kind::Motor) motorStep(b, *m, now);
    else if (b.kind == Kind::Stepper) stepperStep(b, *m, now);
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
void stepRebind();
bool stepMoving(const String &id);
bool stepCommand(Block &b, MotionMem &m, const String &cmd, String &err);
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
      if (b.kind == Kind::Cover && m->decided && (end || fabsf(want - m->pos) > 0.5f)) coverNewTarget(*m, want);  // první cíl po startu = poslední poloha, nejet
    }
    m->target = want;
    m->decided = true;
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
  if (b && b->kind == Kind::Stepper) return stepMoving(id);
  return fabsf(m->target - m->pos) > 0.05f;
}

bool motionCommand(const String &id, const String &cmd, float value, String &err) {
  Block *b = blockMut(id);
  if (!b) {
    err = L("Neznámý prvek.", "Unknown part.");
    return false;
  }
  if (b->kind == Kind::DigitalOut && cmd == "pulse") {
    if (b->pulseMs <= 0) {
      err = L("Spínač není nastavený na impulz.", "The switch isn't set to pulse.");
      return false;
    }
    PulseMem *p = pulseOf(b->id, true);
    if (!p) {
      err = L("Moc impulzních spínačů najednou.", "Too many pulse switches at once.");
      return false;
    }
    pulseStart(*p, b->pulseMs, millis());
    return true;
  }
  if (b->kind == Kind::Buzzer && (cmd == "beep" || cmd == "pulse")) {
    if (!buzzTest(b->id)) {
      err = L("Moc bzučáků najednou.", "Too many buzzers at once.");
      return false;
    }
    return true;
  }
  if (isMotionKind(b->kind)) {
    MotionMem *m = memOf(b->id, true);
    if (!m) {
      err = L("Moc pohyblivých prvků.", "Too many moving parts.");
      return false;
    }
    if (cmd == "goto" || cmd == "open" || cmd == "close") {
      float v = cmd == "open" ? 100 : cmd == "close" ? 0 : clampf(value, b->kind == Kind::Motor ? -100 : 0, 100);
      b->manualValue = v;
      m->frozen = false;
      requestSave();
      return true;
    }
    if (b->kind == Kind::Stepper && (cmd == "home" || cmd == "zero" || cmd == "stop")) {
      bool ok = stepCommand(*b, *m, cmd, err);
      if (ok && cmd == "stop") m->frozen = m->lastRuleSet, m->frozenRule = m->lastRuleTarget;
      return ok;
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
  err = L("Tenhle prvek příkaz nezná.", "This part doesn't know that command.");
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
  bool mute = false;       // automatizace „ticho“ v tomto kroku — přebije „zahraj“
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
    if (tone) pwmTone(z.ch, tone == 2 ? b.freq * 5 / 4 : b.freq);
    else pwmWrite(z.ch, 0);
  } else {
    digitalWrite(b.pin, tone ? HIGH : LOW);
  }
}

void buzzRebind() {
  for (auto &z : buzz) {
    if (!z.id.length()) continue;
    const Block *b = blockOf(z.id);
    if (z.pin >= 0 && (!b || b->kind != Kind::Buzzer || b->pin != z.pin || z.ch >= 0)) {
      if (z.ch >= 0) pwmDetach(z.pin);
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
    for (int c = (chanCount & ~1) - 2; c >= 0; c -= 2) {
      if (chanFreq[c] || chanFreq[c + 1]) continue;
      chanFreq[c] = chanFreq[c + 1] = b.freq;
      ch = c;
      break;
    }
    if (ch < 0) {
      Serial.printf("Bzucak %s: neni volny PWM casovac\n", b.name.c_str());
      continue;
    }
    if (pwmSetup(ch, b.freq, 10) <= 0 || !pwmAttach(b.pin, ch)) {
      Serial.printf("Bzucak %s: PWM nejde\n", b.name.c_str());
      chanFreq[ch] = chanFreq[ch + 1] = 0;
      continue;
    }
    pwmWrite(ch, 0);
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
  if (loop && !z.held && !untilPending(z.testUntil, now)) {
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
    if (z->mute) {
      z->req = false;
      if (z->playing && !z->testUntil) { z->playing = false; buzzOut(b, *z, 0); }
      z->mute = false;
    }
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
  if (z && !z->mute) z->req = true;
}

void buzzSilence(const String &id) {
  BuzzMem *z = buzzOf(id, true);
  if (z) { z->mute = true; z->req = false; }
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
  z->testUntil = (millis() + 3000) | 1;
  return true;
}

/* ---------- Krokový motor ----------
 * STEP (pin), DIR (pin2), EN (pin3, nepovinný, LOW = zapnuto), koncový spínač nuly
 * (pin4, nepovinný, spíná na GND). Kroky generuje časovač 20 kHz (max 10 000 kroků/s),
 * hlavní smyčka jen řídí rychlost (rozjezd a brzdění) a hlídá koncák. Poloha 0–100 %
 * = 0…b.steps kroků. S koncákem po startu nejdřív najede na nulu. */

struct StepIsr {
  volatile int pin = -1;
  volatile uint32_t rate = 0;   // kroků/s
  volatile uint32_t acc = 0;
  volatile int32_t pos = 0;
  volatile int8_t dir = 1;
  volatile bool high = false;
  volatile int32_t stopAt = 0;  // dál v tomto směru nekrokuj
};
static StepIsr sisr[2];
static hw_timer_t *stepTimer = nullptr;
static const uint32_t kStepHz = 20000;

static inline void IRAM_ATTR gpioFast(int pin, bool hi) { boardGpioWrite(pin, hi); }

static void IRAM_ATTR stepIsr() {
  for (int i = 0; i < 2; i++) {
    StepIsr &s = sisr[i];
    if (s.pin < 0) continue;
    if (s.high) {
      gpioFast(s.pin, false);
      s.high = false;
      // i takt se sestupnou hranou se počítá do rychlosti (dřív ne → při 10 000 kroků/s jen ~6 700)
      if (s.rate) {
        s.acc += s.rate;
        if (s.acc > 2 * kStepHz) s.acc = 2 * kStepHz;
      }
      continue;
    }
    if (!s.rate) continue;
    s.acc += s.rate;
    if (s.acc < kStepHz) continue;
    s.acc -= kStepHz;
    if (s.dir > 0 ? s.pos >= s.stopAt : s.pos <= s.stopAt) continue;
    gpioFast(s.pin, true);
    s.high = true;
    s.pos += s.dir;
  }
}

struct StepMem {
  String id;
  int slot = -1;
  float v = 0;               // aktuální rychlost (kroků/s, se znaménkem)
  int32_t keepPos = 0;       // poloha přes přenastavení
  bool keep = false;
  bool known = false;        // ví, kde je (najel na nulu / bez koncáku)
  int homing = 0;            // 1 = hledá koncák
  int32_t homeStart = 0;
  bool homeFail = false;
  uint32_t lastMs = 0, idleSince = 0;
  bool enOff = false;
  int enPin = -1;            // EN z posledního nastavení — po smazání motoru ho vypnout
  bool booted = false;
};
static StepMem steps_[2];

static StepMem *stepOf(const String &id) {
  for (auto &s : steps_) if (s.id.length() && s.id == id) return &s;
  return nullptr;
}

static bool endstopHit(const Block &b) { return b.pin4 >= 0 && digitalRead(b.pin4) == LOW; }

static void stepEnable(const Block &b, StepMem &s, bool on) {
  if (b.pin3 < 0) return;
  if (on == !s.enOff) return;
  digitalWrite(b.pin3, on ? LOW : HIGH);
  s.enOff = !on;
}

void stepRebind() {
  // zastav a zapamatuj polohy
  for (auto &s : steps_) {
    if (!s.id.length()) continue;
    if (s.slot >= 0) {
      sisr[s.slot].rate = 0;
      s.keepPos = sisr[s.slot].pos;
      s.keep = true;
      sisr[s.slot].pin = -1;
    }
    s.slot = -1;
    s.v = 0;
    const Block *b = blockOf(s.id);
    if (s.enPin >= 0 && (!b || b->kind != Kind::Stepper || b->pin3 != s.enPin)) {
      digitalWrite(s.enPin, HIGH);  // budič vypnout — dřív zůstal zapnutý a motor se hřál
      s.enPin = -1;
    }
    if (!b || b->kind != Kind::Stepper) s = StepMem();
  }
  int slot = 0;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Stepper || b.pin < 0 || b.pin2 < 0) continue;
    if (slot >= 2) {
      Serial.printf("Krokovy motor %s: nejvys 2\n", b.name.c_str());
      continue;
    }
    StepMem *s = stepOf(b.id);
    if (!s) {
      for (auto &x : steps_) if (!x.id.length()) { x = StepMem(); x.id = b.id; s = &x; break; }
    }
    if (!s) continue;
    pinMode(b.pin, OUTPUT);
    digitalWrite(b.pin, LOW);
    outPinInit(b.pin2, b.invert ? LOW : HIGH);  // DIR odpovídá q.dir = 1 (dřív LOW → první pohyb pozpátku)
    if (b.pin3 >= 0) { pinMode(b.pin3, OUTPUT); digitalWrite(b.pin3, LOW); }
    s->enPin = b.pin3;
    if (b.pin4 >= 0) pinMode(b.pin4, INPUT_PULLUP);
    s->enOff = false;
    s->slot = slot;
    StepIsr &q = sisr[slot++];
    q.rate = 0;
    q.acc = 0;
    q.high = false;
    q.pos = s->keep ? s->keepPos : 0;
    q.dir = 1;
    q.stopAt = q.pos;
    q.pin = b.pin;
  }
  if (slot && !stepTimer) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    stepTimer = timerBegin(1000000);  // 1 MHz; jádro 3.x si časovač vybere samo
    if (stepTimer) {
      timerAttachInterrupt(stepTimer, &stepIsr);
      timerAlarm(stepTimer, 1000000 / kStepHz, true, 0);
    }
#else
    stepTimer = timerBegin(1, 80, true);  // 1 MHz
    timerAttachInterrupt(stepTimer, &stepIsr, true);
    timerAlarmWrite(stepTimer, 1000000 / kStepHz, true);
    timerAlarmEnable(stepTimer);
#endif
  }
}

static void stepSetDir(const Block &b, StepIsr &q, int8_t d) {
  if (q.dir == d) return;
  q.rate = 0;
  digitalWrite(b.pin2, (d > 0) != b.invert ? HIGH : LOW);
  q.dir = d;
}

static void stepperStep(const Block &b, MotionMem &m, uint32_t now) {
  StepMem *s = stepOf(b.id);
  if (!s || s->slot < 0) return;
  StepIsr &q = sisr[s->slot];
  float dt = s->lastMs ? (now - s->lastMs) / 1000.0f : 0;
  s->lastMs = now;
  int32_t total = b.stepCount > 0 ? b.stepCount : 1;
  float vmax = b.speed > 0 ? b.speed : 800;
  float acc = b.accel > 0 ? b.accel : 1600;
  if (!s->booted) {
    s->booted = true;
    if (b.pin4 < 0) {
      // bez koncáku: věř poslední uložené poloze
      if (!s->keep) q.pos = q.stopAt = (int32_t)(b.manualValue / 100.0f * total);
      s->known = true;
    } else if (!s->keep) {
      s->homing = 1;
      s->homeStart = q.pos;
    }
  }
  int32_t pos = q.pos;
  // koncák nuly: při jízdě dolů nebo hledání = tady je 0
  if (b.pin4 >= 0 && q.dir < 0 && endstopHit(b) && (s->homing || q.rate)) {
    q.rate = 0;
    s->v = 0;
    q.pos = 0;
    pos = 0;
    q.stopAt = 0;
    s->known = true;
    s->homing = 0;
    s->homeFail = false;
  }
  if (s->homing) {
    // hledej nulu pomalu (třetina rychlosti), nejvýš 1,2× celá dráha
    stepEnable(b, *s, true);
    stepSetDir(b, q, -1);
    q.stopAt = INT32_MIN / 2;
    if (abs(s->homeStart - pos) > total + total / 5) {
      q.rate = 0;
      s->v = 0;
      s->homing = 0;
      s->homeFail = true;
      s->known = false;
      q.stopAt = pos;
      return;
    }
    float hv = vmax / 3 < 100 ? 100 : vmax / 3;
    s->v = s->v - acc * dt;
    if (s->v < -hv) s->v = -hv;
    q.rate = (uint32_t)(-s->v);
    m.pos = pos * 100.0f / total;
    return;
  }
  if (!s->known) {
    q.rate = 0;
    s->v = 0;
    m.pos = pos * 100.0f / total;
    return;
  }
  int32_t goal = (int32_t)lroundf(m.target / 100.0f * total);
  int32_t dist = goal - pos;
  float v = s->v;
  if (dist == 0) v = 0;  // je v cíli (časovač dál nekrokuje)
  else {
    float want = dist > 0 ? 1 : -1;
    float brake = sqrtf(2.0f * acc * (float)abs(dist));
    bool wrongWay = v != 0 && ((v > 0) != (want > 0));
    if (wrongWay || fabsf(v) > brake) {
      float nv = fabsf(v) - acc * dt;
      v = nv <= 0 ? 0 : (v > 0 ? nv : -nv);
      if (!wrongWay && fabsf(v) < 40) v = want * 40;  // dojeď posledních pár kroků
    } else {
      float nv = fabsf(v) + acc * dt;
      if (nv > vmax) nv = vmax;
      if (nv < 40) nv = 40;
      v = want * nv;
    }
  }
  s->v = v;
  if (v != 0) {
    stepEnable(b, *s, true);
    s->idleSince = now;
    stepSetDir(b, q, v > 0 ? 1 : -1);
    q.stopAt = (q.dir > 0) == (dist > 0) ? goal : pos;
    q.rate = (uint32_t)fabsf(v);
  } else {
    q.rate = 0;
    q.stopAt = pos;
    if (b.relax && now - s->idleSince > 1500) stepEnable(b, *s, false);
  }
  m.pos = pos * 100.0f / total;
}

bool stepHomed(const String &id) {
  StepMem *s = stepOf(id);
  return s && s->known;
}
int stepHoming(const String &id) {
  StepMem *s = stepOf(id);
  if (!s) return 0;
  return s->homing ? 1 : (s->homeFail ? -1 : 0);
}
bool stepMoving(const String &id) {
  StepMem *s = stepOf(id);
  return s && s->slot >= 0 && (s->homing || sisr[s->slot].rate > 0);
}
bool stepCommand(Block &b, MotionMem &m, const String &cmd, String &err) {
  StepMem *s = stepOf(b.id);
  if (!s || s->slot < 0) {
    err = L("Krokový motor není připojený (STEP a DIR).", "The stepper motor isn't connected (STEP and DIR).");
    return false;
  }
  StepIsr &q = sisr[s->slot];
  int32_t total = b.stepCount > 0 ? b.stepCount : 1;
  if (cmd == "home") {
    if (b.pin4 < 0) {
      err = L("Bez koncového spínače nejde najet na nulu — použij „Tady je nula“.", "Without a limit switch it can't home to zero — use “Zero is here”.");
      return false;
    }
    s->homing = 1;
    s->homeStart = q.pos;
    s->homeFail = false;
    return true;
  }
  if (cmd == "zero") {
    q.rate = 0;
    s->v = 0;
    q.pos = 0;
    q.stopAt = 0;
    s->known = true;
    s->homing = 0;
    b.manualValue = 0;
    m.target = 0;
    requestSave();
    return true;
  }
  if (cmd == "stop") {
    // zabrzdi: cíl = kam dojede při brzdění
    float acc = b.accel > 0 ? b.accel : 1600;
    float d = s->v * s->v / (2 * acc);
    int32_t at = q.pos + (int32_t)(s->v > 0 ? d : -d);
    if (at < 0) at = 0;
    if (at > total) at = total;
    s->homing = 0;
    b.manualValue = roundf(at * 100.0f / total);
    m.target = at * 100.0f / total;
    requestSave();
    return true;
  }
  err = L("Tenhle prvek příkaz nezná.", "This part doesn't know that command.");
  return false;
}
