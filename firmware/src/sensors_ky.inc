// Čidla ze sady KY (zahrnuto do sensors.cpp za sensors_v3.inc):
//  - sound    KY-037 / KY-038: hlasitost z analogového výstupu (AO) — rozkmit signálu za 30 ms
//  - pulse    KY-039: tep (BPM) z analogového výstupu — vzorkuje se ~50× za sekundu ve smyčce
//  - joystick KY-023: jedna osa (X nebo Y) −100…100 %, tlačítko SW je samostatná karta „Tlačítko“
//  - ir       KY-022: přijímač dálkového ovládání (protokol NEC) — hodnota = kód tlačítka, dokud se drží

// ---------- Zvuk ----------
static bool readSound(const Block &b, Reading &r) {
  if (b.pin < 0) return false;
  analogSetPinAttenuation(b.pin, ADC_11db);
  int lo = 4095, hi = 0;
  uint32_t t0 = micros();
  int n = 0;
  while (micros() - t0 < 30000 && n < 2000) {  // 30 ms = aspoň 1 perioda 50 Hz bručení
    int v = analogRead(b.pin);
    if (v < lo) lo = v;
    if (v > hi) hi = v;
    n++;
  }
  if (n < 10) return false;
  float pp = (hi - lo) / 4095.0f * 3.3f;  // rozkmit ve voltech
  float sens = b.scale > 0 ? b.scale : 1.0f;
  float pct = pp / 1.0f * 100.0f * sens;  // 1 V rozkmitu = 100 % při citlivosti 1
  r.value = pct < 0 ? 0 : (pct > 100 ? 100 : pct);
  r.value += b.offset;
  r.extra = pp;
  r.hasExtra = true;
  r.valid = true;
  return true;
}

// ---------- Tep ----------
struct PulseMem {
  int pin = -1;
  uint32_t lastSample = 0, lastBeat = 0;
  float base = NAN, amp = 0, prevDev = 0, bpm = 0;
  int beats = 0;
};
static PulseMem pulseMem;

static void pulseFast(uint32_t now) {
  PulseMem &p = pulseMem;
  if (p.pin < 0 || now - p.lastSample < 20) return;
  p.lastSample = now;
  float v = (float)analogReadMilliVolts(p.pin);
  if (isnan(p.base)) { p.base = v; return; }
  p.base += 0.02f * (v - p.base);            // pomalá střední hodnota (odstraní stejnosměrnou složku)
  float dev = v - p.base;
  p.amp += 0.05f * (fabsf(dev) - p.amp);     // průměrný rozkmit
  // úder = průchod nahoru přes 60 % rozkmitu, nejdřív 300 ms po minulém (max 200 BPM)
  if (p.amp > 2.0f && p.prevDev < 0.6f * p.amp && dev >= 0.6f * p.amp && now - p.lastBeat > 300) {
    uint32_t iv = now - p.lastBeat;
    if (p.lastBeat && iv >= 300 && iv <= 1500) {
      float b = 60000.0f / iv;
      p.bpm = p.beats < 2 ? b : p.bpm + 0.3f * (b - p.bpm);
      p.beats++;
    }
    p.lastBeat = now;
  }
  p.prevDev = dev;
}

static bool readPulse(const Block &b, Reading &r) {
  PulseMem &p = pulseMem;
  if (p.pin != b.pin) return false;
  uint32_t now = millis();
  bool alive = p.lastBeat && now - p.lastBeat < 3000 && p.beats >= 3;
  if (!alive) {
    if (p.lastBeat && now - p.lastBeat >= 3000) p.beats = 0;
    return false;
  }
  r.value = p.bpm;
  r.extra = p.amp;
  r.hasExtra = true;
  r.valid = true;
  return true;
}

// ---------- Joystick ----------
static bool readJoystick(const Block &b, Reading &r) {
  if (b.pin < 0) return false;
  float v = readVolts(b.pin);
  float c = 1.65f;  // střed (poloviční napětí)
  float pct = (v - c) / c * 100.0f;
  if (fabsf(pct) < 6.0f) pct = 0;  // mrtvá zóna — v klidu přesně 0
  if (b.invert) pct = -pct;
  r.value = pct < -100 ? -100 : (pct > 100 ? 100 : pct);
  r.extra = v;
  r.hasExtra = true;
  r.valid = true;
  return true;
}

// ---------- IR přijímač (NEC) ----------
// Dekóduje se v přerušení z odstupu sestupných hran: začátek 13,5 ms, opakování 11,25 ms,
// bit 0 = 1,125 ms, bit 1 = 2,25 ms. 32 bitů: adresa, ~adresa (nebo vyšší bajt adresy), kód, ~kód.
struct IrRx {
  volatile int pin = -1;
  volatile uint32_t lastEdge = 0, bits = 0, data = 0;
  volatile bool inFrame = false;
  volatile uint32_t code = 0, codeAt = 0;  // poslední celý kód a kdy přišel (nebo jeho opakování)
  volatile bool have = false;
};
static IrRx irRx;

static void IRAM_ATTR irIsr() {
  uint32_t now = micros();
  uint32_t dt = now - irRx.lastEdge;
  irRx.lastEdge = now;
  if (dt > 12500 && dt < 14500) {  // začátek rámce
    irRx.inFrame = true;
    irRx.bits = 0;
    irRx.data = 0;
    return;
  }
  if (dt > 10500 && dt < 12500) {  // opakování (tlačítko se drží)
    if (irRx.have && now / 1000 - irRx.codeAt < 250) irRx.codeAt = now / 1000;
    irRx.inFrame = false;
    return;
  }
  if (!irRx.inFrame) return;
  if (dt > 800 && dt < 1500) irRx.bits++;
  else if (dt > 1800 && dt < 2700) { irRx.data |= (1UL << irRx.bits); irRx.bits++; }
  else { irRx.inFrame = false; return; }
  if (irRx.bits >= 32) {
    irRx.inFrame = false;
    uint8_t cmd = (irRx.data >> 16) & 0xFF, ncmd = (irRx.data >> 24) & 0xFF;
    if ((uint8_t)(cmd ^ ncmd) != 0xFF) return;  // poškozený rámec
    irRx.code = irRx.data;
    irRx.codeAt = now / 1000;
    irRx.have = true;
  }
}

static void bindIr() {
  int want = -1;
  for (auto &b : gCfg.blocks) if (b.kind == Kind::Sensor && b.source == "ir" && b.pin >= 0) { want = b.pin; break; }
  if (want == irRx.pin) return;
  if (irRx.pin >= 0) detachInterrupt(digitalPinToInterrupt(irRx.pin));
  irRx.pin = -1;
  irRx.have = false;
  if (want < 0) return;
  pinMode(want, INPUT_PULLUP);  // výstup přijímače je v klidu HIGH
  attachInterrupt(digitalPinToInterrupt(want), irIsr, FALLING);
  irRx.pin = want;
}

static bool readIr(const Block &b, Reading &r) {
  if (irRx.pin != b.pin) return false;
  uint32_t code = irRx.code;
  bool have = irRx.have;
  uint32_t at = irRx.codeAt;
  uint8_t a0 = code & 0xFF, a1 = (code >> 8) & 0xFF;
  uint16_t addr = (uint8_t)(a0 ^ a1) == 0xFF ? a0 : (uint16_t)(a0 | (a1 << 8));  // NEC / rozšířený NEC
  uint8_t cmd = (code >> 16) & 0xFF;
  bool held = have && (uint32_t)millis() - at < 400;
  r.value = held ? cmd : -1;  // −1 = nic se nemačká
  r.extra = have ? (float)addr * 256.0f + cmd : -1;  // poslední kód (stránka ukáže adresu a tlačítko)
  r.hasExtra = true;
  r.valid = true;
  return true;
}

// ---------- společné ----------
static void kyRebind() {
  pulseMem = PulseMem();
  for (auto &b : gCfg.blocks)
    if (b.kind == Kind::Sensor && b.source == "pulse" && b.pin >= 0) { pulseMem.pin = b.pin; analogSetPinAttenuation(b.pin, ADC_11db); break; }
  bindIr();
}

static void kyFast(uint32_t now) { pulseFast(now); }

/** Vrací true, když blok patří sem (r vyplní, jen když je hodnota). */
static bool kyRead(const Block &b, Reading &r) {
  const String &s = b.source;
  if (s == "sound") { readSound(b, r); return true; }
  if (s == "pulse") { readPulse(b, r); return true; }
  if (s == "joystick") { readJoystick(b, r); return true; }
  if (s == "ir") { readIr(b, r); return true; }
  return false;
}
