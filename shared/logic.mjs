export const CURVE_W = 1000;
export const CURVE_H = 300;

/* ---------- v3.2 Desky ----------
 * Stejné tabulky jako firmware/src/board.cpp — drž je v souladu.
 * pins = volné GPIO (bez flash, USB, UART0, BOOT), inputOnly = umí jen vstup,
 * analog = ADC1 (funguje i s Wi-Fi), rgb = barevná LED na desce (první = výchozí),
 * i2c = doporučené SDA/SCL, ledc = počet PWM kanálů. Desku vybírá jen aplikace na PC;
 * stránka v desce použije čip, na kterém běží. */
export const BOARDS = {
  esp32s3: {
    name: "ESP32-S3", env: "esp32s3", fsKB: 1600, fsKBNoOta: 4864, chipFamily: "ESP32-S3", flash: "8 MB",
    boards: "DevKitC-1, N16R8 a klony",
    pins: [1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21, 38, 39, 40, 41, 42, 47],
    inputOnly: [], analog: [1, 2, 4, 5, 6, 7, 8, 9, 10], rgb: [48, 38], i2c: [8, 9], ledc: 8,
    notes: {},
    rgbNames: { 48: "GPIO 48 — DevKitC-1 v1.0 / klony", 38: "GPIO 38 — DevKitC-1 v1.1" }
  },
  esp32: {
    name: "ESP32 (klasická)", env: "esp32", fsKB: 192, fsKBNoOta: 2112,
    bleOff: "Bluetooth teploměry na klasickém ESP32 zatím nejdou — firmware s Bluetooth se do jeho paměti nevejde. Použij ESP32-S3 nebo ESP32-C3.", chipFamily: "ESP32", flash: "4 MB",
    boards: "ESP32-WROOM-32, DevKit V1 (30/38 pinů), NodeMCU-32S",
    pins: [2, 4, 5, 12, 13, 14, 15, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33, 34, 35, 36, 39],
    inputOnly: [34, 35, 36, 39], analog: [32, 33, 34, 35, 36, 39], rgb: [], i2c: [21, 22], ledc: 16,
    notes: { 2: "LED na desce", 5: "při startu HIGH", 12: "při startu nesmí být HIGH", 15: "při startu HIGH", 16: "u WROVER zabraný", 17: "u WROVER zabraný", 34: "jen vstup", 35: "jen vstup", 36: "jen vstup (VP)", 39: "jen vstup (VN)" },
    rgbNames: {}
  },
  esp32s2: {
    name: "ESP32-S2", env: "esp32s2", fsKB: 192, fsKBNoOta: 2112, chipFamily: "ESP32-S2", flash: "4 MB",
    boards: "Lolin/Wemos S2 mini, Saola-1 (bez Bluetooth)",
    pins: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 21, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42],
    inputOnly: [], analog: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10], rgb: [18], i2c: [33, 35], ledc: 8,
    notes: { 15: "LED na S2 mini" },
    rgbNames: { 18: "GPIO 18 — Saola-1" }
  },
  esp32c3: {
    name: "ESP32-C3", env: "esp32c3", fsKB: 192, fsKBNoOta: 2112, bleEnv: "esp32c3ble", fsKBBle: 1472, chipFamily: "ESP32-C3", flash: "4 MB",
    boards: "SuperMini, XIAO ESP32C3, DevKitM-1",
    pins: [0, 1, 2, 3, 4, 5, 6, 7, 10, 20, 21],
    inputOnly: [], analog: [0, 1, 2, 3, 4], rgb: [8], i2c: [4, 5], ledc: 6,
    notes: { 2: "při startu HIGH", 20: "RX", 21: "TX" },
    rgbNames: { 8: "GPIO 8 — LED na desce (DevKitM-1: barevná, SuperMini: modrá)" }
  }
};
export const DEFAULT_BOARD = "esp32s3";

/* ---------- v3.3 Záznamy (logy) čidel ----------
 * Deska ukládá průměr za interval do paměti flash, drží ho zvolený počet dní a pak
 * nejstarší přepisuje. Soubor má pevnou velikost (zabere se hned celý). Stejné volby
 * a výpočet jako firmware/src/datalog.cpp. */
export const LOG_EVERY = [0, 60, 300, 600, 900, 1800, 3600];
export const LOG_KEEP = [1, 3, 7, 14, 30, 90, 365];
export const LOG_KINDS = ["sensor", "temperature", "analog_channel"];
const LOG_HEAD = 20, LOG_REC = 8, FS_BLOCK = 4096;
export function canLog(b) { return !!b && LOG_KINDS.includes(b.kind); }
export function logOn(b) { return canLog(b) && Number(b.logEvery) > 0; }
export function logRecords(b) {
  if (!logOn(b)) return 0;
  return Math.max(2, Math.min(600000, Math.floor((Number(b.logKeep) || 7) * 86400 / Number(b.logEvery))));
}
/** Kolik bajtů zabere záznam v paměti (zaokrouhleno na bloky flash + blok na údaje o souboru). */
export function logBytes(b) {
  const n = logRecords(b);
  return n ? Math.ceil((LOG_HEAD + n * LOG_REC) / FS_BLOCK) * FS_BLOCK + FS_BLOCK : 0;
}
export function logTotalBytes(config) { return ((config && config.blocks) || []).reduce((a, b) => a + logBytes(b), 0); }
/** Kolik místa smí logy zabrat: 70 % souborového systému (zbytek nastavení, žurnál, dávkovač). */
/** Místo pro záznamy. storage „noota“ = rozdělení bez zálohy programu → úložiště dostane i místo druhého programu.
 *  storage „ble“ = varianta s Bluetooth na 4 MB deskách (jeden velký program, menší úložiště). */
export function logBudgetBytes(boardId, storage) {
  const b = BOARDS[boardId] || BOARDS[DEFAULT_BOARD];
  const kb = storage === "noota" ? b.fsKBNoOta : storage === "ble" && b.bleEnv ? b.fsKBBle : b.fsKB;
  return Math.floor(kb * 1024 * 0.7 / FS_BLOCK) * FS_BLOCK;
}
/** Limity návrhu (stejné jako ve firmwaru: 32 karet v enginu, návrh max 64 kB přes web i USB). */
export const MAX_BLOCKS = 32;
export const MAX_CONFIG_BYTES = 65536;
export function fmtBytes(n) {
  if (n < 1024) return n + " B";
  if (n < 1024 * 1024) return Math.round(n / 1024) + " kB";
  return (Math.round(n / 1024 / 1024 * 10) / 10).toString().replace(".", decSep()) + " MB";
}
export function logEveryText(sec) {
  sec = Number(sec);
  if (!sec) return "neukládat";
  return sec >= 3600 ? (sec / 3600 === 1 ? "každou hodinu" : "každé " + sec / 3600 + " h") : (sec / 60 === 1 ? "každou minutu" : "každých " + sec / 60 + " min");
}
export function logKeepText(days) {
  days = Number(days);
  if (days === 1) return "1 den";
  if (days === 7) return "1 týden";
  if (days === 14) return "2 týdny";
  if (days === 30) return "1 měsíc";
  if (days === 90) return "3 měsíce";
  if (days === 365) return "1 rok";
  return days + (days < 5 ? " dny" : " dní");
}
export function normalizeLog(b) {
  if (!canLog(b)) { delete b.logEvery; delete b.logKeep; return; }
  const ev = Number(b.logEvery) || 0;
  b.logEvery = LOG_EVERY.includes(ev) ? ev : 0;
  const kp = Number(b.logKeep) || 7;
  b.logKeep = LOG_KEEP.includes(kp) ? kp : 7;
  if (!b.logEvery) { delete b.logEvery; delete b.logKeep; }
}
let boardNow = DEFAULT_BOARD;
export function boardOf(config) { return BOARDS[config && config.board] ? config.board : DEFAULT_BOARD; }
export function currentBoard() { return BOARDS[boardNow]; }
export function currentBoardId() { return boardNow; }

/** Volné GPIO aktuální desky (pole se přepisuje na místě — odkazy na něj zůstávají platné). */
export const USABLE = BOARDS.esp32s3.pins.slice();

/** Poznámky k jednotlivým GPIO v nabídce pinů (podle desky).
 *  Pozor: template.html čte PIN_NOTES[p] v pinOptions() i v průvodci, takže
 *  tenhle symbol musí vždy existovat, jinak render edit/průvodce spadne. */
export const PIN_NOTES = {};

/** Výchozí pin barevné LED desky (−1 = deska ji nemá). */
export let BOARD_RGB_PIN = 48;

/** Přepne tabulky pinů na jinou desku. */
export function setBoard(id) {
  boardNow = BOARDS[id] ? id : DEFAULT_BOARD;
  const b = BOARDS[boardNow];
  USABLE.length = 0;
  USABLE.push(...b.pins);
  for (const k of Object.keys(PIN_NOTES)) delete PIN_NOTES[k];
  Object.assign(PIN_NOTES, b.notes);
  BOARD_RGB_PIN = b.rgb.length ? b.rgb[0] : -1;
  return b;
}
export function pinInputOnly(pin) { return currentBoard().inputOnly.includes(Number(pin)); }
export function pinAnalog(pin) { return currentBoard().analog.includes(Number(pin)); }
/** „1–18, 21, 38–42“ — souvislé řady zkrátí. */
export function pinListText(list) {
  const a = list.slice().sort((x, y) => x - y);
  const out = [];
  for (let i = 0; i < a.length;) {
    let j = i;
    while (j + 1 < a.length && a[j + 1] === a[j] + 1) j++;
    out.push(j > i + 1 ? a[i] + "–" + a[j] : j === i + 1 ? a[i] + ", " + a[j] : String(a[i]));
    i = j + 1;
  }
  return out.join(", ");
}
export function analogPinsText() { return "GPIO " + pinListText(currentBoard().analog.filter((p) => USABLE.includes(p))); }
/** Smí být pin jen vstupní? which: 1 = pin, 2 = pin2, 3 = pin3, 4 = pin4. (Shodné s firmwarem.) */
export function pinMayBeInputOnly(b, which) {
  if (!b) return false;
  if (b.kind === "binary_sensor" || b.kind === "analog_mux") return which === 1;
  if (b.kind === "stepper") return which === 4;
  if (b.kind === "spi_bus") return which === 5;  // MISO
  if (b.kind === "sensor") {
    const s = b.source;
    if (["ph", "tds", "ntc", "soil", "mq", "orp", "ec", "level", "do", "winddir", "flow", "counter"].includes(s)) return which === 1;
    if (KY_SOURCES.has(s)) return which === 1;
    if (s === "encoder") return true;
    if (s === "hx711") return which === 1;
    if (UART_SPI.has(s)) return which === 1;  // RX / SO
    if (s === "hcsr04") return which === 2;
  }
  return false;
}
/** Prvek měří napětí (musí být na analogovém pinu). */
export function pinNeedsAnalog(b) {
  if (!b) return false;
  if (b.kind === "analog_mux") return true;
  if (b.kind === "analog_channel") return !b.input;
  return b.kind === "sensor" && ["ph", "tds", "ntc", "soil", "mq", "orp", "ec", "level", "do", "winddir", "sound", "pulse", "joystick"].includes(b.source);
}
/** Piny, které na nové desce nejdou — [{block, field, pin}] (pro přechod na jinou desku). */
export function pinsInvalidFor(config, boardId) {
  const b = BOARDS[boardId] || BOARDS[DEFAULT_BOARD];
  const bad = [];
  for (const blk of (config && config.blocks) || []) {
    const role = pinRole(blk);
    if (role === "none") continue;
    if (blk.kind === "board_rgb") { if (!b.rgb.length) bad.push({ block: blk, field: "pin", pin: Number(blk.pin) }); continue; }
    if (blk.kind === "pixel_strip" && b.rgb.includes(Number(blk.pin))) continue;  // pásek smí na pin deskové LED
    const fields = ["pin"];
    if (role === "i2c" || role === "dual") fields.push("pin2");
    for (const f of ["pin3", "pin4"]) if (Number(blk[f]) >= 0 && (blk.kind === "stepper" || blk.source === "encoder" || blk.source === "max31855" || blk.source === "max31865")) fields.push(f);
    for (const f of fields) {
      const p = Number(blk[f]);
      const which = { pin: 1, pin2: 2, pin3: 3, pin4: 4 }[f];
      const ok = b.pins.includes(p) && !(b.inputOnly.includes(p) && !pinMayBeInputOnly(blk, which)) && !(f === "pin" && pinNeedsAnalog(blk) && !b.analog.includes(p));
      if (!ok) bad.push({ block: blk, field: f, pin: p });
    }
  }
  return bad;
}

export const LOOKS = {
  pwm_curve: [
    { id: "graf", name: "Graf dne" },
    { id: "cislo", name: "Velké číslo" },
    { id: "posuvnik", name: "Posuvník" }
  ],
  pwm_map: [
    { id: "cislo", name: "Velké číslo" },
    { id: "posuvnik", name: "Posuvník" }
  ],
  digital_out: [
    { id: "spinac", name: "Spínač" },
    { id: "kompakt", name: "Kompakt" }
  ],
  digital_schedule: [
    { id: "spinac", name: "Spínač" },
    { id: "kompakt", name: "Kompakt" }
  ],
  temperature: [
    { id: "cislo", name: "Velké číslo" },
    { id: "budik", name: "Teploměr" }
  ],
  thermostat: [
    { id: "termostat", name: "Termostat" },
    { id: "kompakt", name: "Kompakt" }
  ],
  sensor: [
    { id: "cislo", name: "Velké číslo" },
    { id: "budik", name: "Teploměr" }
  ],
  display: [
    { id: "cislo", name: "Text" }
  ],
  rule: [
    { id: "veta", name: "Věta" }
  ],
  pwm_group: [
    { id: "graf", name: "Graf dne (skladba)" },
    { id: "kanaly", name: "Kanály" }
  ],
  board_rgb: [
    { id: "swatch", name: "Barva" },
    { id: "kompakt", name: "Kompakt" }
  ],
  // LED pásek: stejné podoby jako LED na desce — dřív žádné, karta byla vždy kompaktní bez ovládání
  pixel_strip: [
    { id: "swatch", name: "Barva" },
    { id: "kompakt", name: "Kompakt" }
  ],
  i2c_expander: [
    { id: "kompakt", name: "Kompakt" }
  ],
  doser: [
    { id: "cislo", name: "Dávkování" },
    { id: "kompakt", name: "Kompakt" }
  ],
  notify: [
    { id: "kompakt", name: "Kompakt" }
  ],
  buzzer: [
    { id: "kompakt", name: "Kompakt" }
  ],
  stepper: [
    { id: "osa", name: "Osa" },
    { id: "posuvnik", name: "Posuvník" },
    { id: "kompakt", name: "Kompakt" }
  ],
  motor: [
    { id: "vrtule", name: "Vrtule" },
    { id: "posuvnik", name: "Posuvník" },
    { id: "kompakt", name: "Kompakt" }
  ],
  cover: [
    { id: "okno", name: "Okno" },
    { id: "posuvnik", name: "Posuvník" },
    { id: "kompakt", name: "Kompakt" }
  ],
  servo: [
    { id: "poloha", name: "Ručička" },
    { id: "posuvnik", name: "Posuvník" },
    { id: "kompakt", name: "Kompakt" }
  ]
};

/* ---------- v3.1 Pohyb: servo, roleta, motory ---------- */
/** Druhy, které řídí firmware motion.cpp. Poloha/výkon je 0–100 %. */
export const MOTION_KINDS = new Set(["servo", "cover", "motor", "stepper"]);
/** Další vlastní piny prvku navíc k pin/pin2 (krokový motor: EN, koncák nuly). */
export function extraPins(b) {
  const pins = (list) => list.map(Number).filter((p) => Number.isFinite(p) && p >= 0);
  // stejně jako firmware (ownExtraPins): výběr multiplexeru, SPI sběrnice, displej mimo I2C
  if (b && b.kind === "analog_mux") return pins([b.s0, b.s1, b.s2, b.s3, b.en]);
  if (b && b.kind === "spi_bus") return pins([b.pin2 ?? b.mosi, b.v4 ?? b.miso, b.kh ?? b.cs]);
  if (b && b.kind === "display" && pinRole(b) === "exclusive") return pins([b.pin2]);
  if (b && b.kind === "sensor" && b.source === "encoder") return Number(b.pin3) >= 0 ? [Number(b.pin3)] : [];
  if (b && b.kind === "sensor" && (b.source === "max31855" || b.source === "max31865")) return (b.source === "max31865" ? [Number(b.pin3), Number(b.pin4)] : [Number(b.pin3)]).filter((p) => Number.isFinite(p) && p >= 0);
  if (!b || b.kind !== "stepper") return [];
  return [Number(b.pin3), Number(b.pin4)].filter((p) => Number.isFinite(p) && p >= 0);
}
/** Otočný knoflík: rozsah inMin…inMax, krok scale na cvaknutí, start offset, v4 = impulzů na cvaknutí. */
/** Analogový kanál: vstup ve voltech (deska čte V). Staré návrhy měly čísla převodníku 0–4095 → přepočet. */
export function normalizeAnalogChannel(b) {
  let lo = Number(b.inMin), hi = Number(b.inMax);
  if (!Number.isFinite(lo)) lo = 0;
  if (!Number.isFinite(hi)) hi = 3.3;
  if (Math.abs(lo) > 10 || Math.abs(hi) > 10) { lo = lo / 4095 * 3.3; hi = hi / 4095 * 3.3; }
  b.inMin = Math.round(clamp(lo, -10, 10) * 1000) / 1000;
  b.inMax = Math.round(clamp(hi, -10, 10) * 1000) / 1000;
  const oLo = Number(b.outMin), oHi = Number(b.outMax);
  b.outMin = Number.isFinite(oLo) ? clamp(oLo, -100000, 100000) : Number.isFinite(Number(b.offset)) ? Number(b.offset) : 0;
  b.outMax = Number.isFinite(oHi) ? clamp(oHi, -100000, 100000) : b.outMin + (Number.isFinite(Number(b.scale)) ? Number(b.scale) : 100);
  delete b.offset;
  delete b.scale;
}
export function normalizeEncoder(b) {
  const num = (v, d) => (Number.isFinite(Number(v)) && v !== "" && v != null ? Number(v) : d);
  b.inMin = clamp(num(b.inMin, 0), -100000, 100000);
  b.inMax = clamp(num(b.inMax, 100), -100000, 100000);
  b.scale = clamp(num(b.scale, 5), 0.001, 10000);
  b.offset = clamp(num(b.offset, 0), -100000, 100000);
  b.v4 = [1, 2, 4].includes(Number(b.v4)) ? Number(b.v4) : 4;
  b.pin3 = Math.round(num(b.pin3, -1));
  if (b.pin3 < 0) b.pin3 = -1;
  b.invert = !!b.invert;
  b.metric = "value";
  return b;
}
/** Dálkoměry (laser VL53L0X/L1X, ultrazvuk HC-SR04) — mají kalibraci „odkud kam“. */
export const DISTANCE_SOURCES = new Set(["vl53l0x", "vl53l1x", "hcsr04"]);
export function isDistanceSensor(b) {
  return !!(b && b.kind === "sensor" && DISTANCE_SOURCES.has(b.source));
}
/**
 * Kalibrace dálkoměru. mode: "cm" vzdálenost od čidla (+ korekce offset),
 * "level" výška nad dnem = inMin − vzdálenost (inMin = vzdálenost čidla ke dnu),
 * "pct" naplnění: inMin = vzdálenost při 0 % (prázdné), inMax = vzdálenost při 100 % (plné).
 */
export function normalizeDistance(b) {
  const num = (v, d) => (Number.isFinite(Number(v)) && v !== "" && v != null ? Number(v) : d);
  b.mode = b.mode === "level" || b.mode === "pct" ? b.mode : "cm";
  b.offset = clamp(num(b.offset, 0), -50, 50);
  b.inMin = clamp(num(b.inMin, 100), 0, 1000);
  b.inMax = clamp(num(b.inMax, 10), 0, 1000);
  b.metric = "value";
  return b;
}
/** Naměřená vzdálenost (cm, už s korekcí) → hodnota karty podle kalibrace. Shodné s firmwarem. */
export function distanceValue(cm, b) {
  if (!Number.isFinite(cm)) return NaN;
  const mode = b && b.mode;
  const far = Number(b && b.inMin), near = Number(b && b.inMax);
  if (mode === "level") return Math.max(0, far - cm);
  if (mode === "pct") {
    if (!(Math.abs(far - near) >= 0.5)) return NaN;  // body splývají — nejde spočítat
    return clamp(((far - cm) / (far - near)) * 100, 0, 100);
  }
  return cm;
}
/** Čítač pulzů: scale = pulzů na jednotku, metric total / min / hour. */
export function normalizeCounter(b) {
  b.scale = clamp(Number(b.scale) || 1, 0.001, 100000);
  if (!["total", "min", "hour"].includes(b.metric)) b.metric = "min";
  if (b.mode !== "rain" && b.mode !== "wind") delete b.mode;
  return b;
}
/** Krokový motor: kroky na celou dráhu, rychlost (kroků/s), zrychlení (kroků/s²). */
export function normalizeStepper(b) {
  const num = (v, d) => (Number.isFinite(Number(v)) && v !== "" && v != null ? Number(v) : d);
  b.stepCount = Math.round(clamp(num(b.stepCount, 3200), 10, 1000000));
  b.speed = Math.round(clamp(num(b.speed, 800), 10, 10000));
  b.accel = Math.round(clamp(num(b.accel, 1600), 10, 50000));
  b.pin3 = Math.round(num(b.pin3, -1));
  b.pin4 = Math.round(num(b.pin4, -1));
  if (b.pin3 < 0) b.pin3 = -1;
  if (b.pin4 < 0) b.pin4 = -1;
  b.relax = !!b.relax && b.pin3 >= 0;
  b.invert = !!b.invert;
  b.manualValue = clamp(Number(b.manualValue) || 0, 0, 100);
  return b;
}
/** Rozsah hodnoty pohybu: motor −100…100 % (záporné = dozadu), ostatní 0…100 %. */
export function motionMin(b) { return b && b.kind === "motor" ? -100 : 0; }
/** DC motor: driver in1in2 (L298N, DRV8833, L9110) nebo pwmdir (PWM + směr), rozjezd 0–30 s. */
export function normalizeMotor(b) {
  b.mode = b.mode === "pwmdir" ? "pwmdir" : "in1in2";
  b.travel = clamp(Number(b.travel ?? 1), 0, 30);
  if (!Number.isFinite(b.travel)) b.travel = 1;
  b.manualValue = clamp(Number(b.manualValue) || 0, -100, 100);
  const f = Math.round(Number(b.freq) || 1000);
  b.freq = f < 100 || f > 20000 ? 1000 : f;
  b.invert = !!b.invert;
  return b;
}
/** Bzučák: melodie (stejné jako motion.cpp). seg = [ms, tón] — 0 ticho, 1 základní, 2 vyšší. */
export const BUZZ_PATTERNS = {
  pip: { name: "Pípnutí", segs: [[150, 1]] },
  pip2: { name: "Píp píp", segs: [[110, 1], [110, 0], [110, 1]] },
  pip3: { name: "3× pípnout", segs: [[100, 1], [100, 0], [100, 1], [100, 0], [100, 1]] },
  dingdong: { name: "Ding-dong", segs: [[380, 2], [40, 0], [550, 1]] },
  alarm: { name: "Poplach", loop: true, segs: [[250, 2], [250, 0], [250, 1], [250, 0]] },
  trvale: { name: "Trvale", loop: true, segs: [[150, 1]] }
};
export function buzzPattern(b) { return BUZZ_PATTERNS[b && b.mode] || BUZZ_PATTERNS.pip; }
export function normalizeBuzzer(b) {
  b.passive = !!b.passive;
  const f = Math.round(Number(b.freq) || 2700);
  b.freq = f < 200 || f > 8000 ? 2700 : f;
  if (!BUZZ_PATTERNS[b.mode]) b.mode = "pip";
  return b;
}
/** Hraje bzučák v čase t (s)? (náhled) */
export function buzzSounding(b, m, t) {
  if (!m || !m.playing) return false;
  const p = buzzPattern(b);
  const total = p.segs.reduce((a, s) => a + s[0], 0) / 1000;
  let x = t - m.start;
  if (p.loop) {
    if (!m.held && t >= (m.testUntil || 0)) { m.playing = false; return false; }
    x %= total;
  } else if (x >= total) { m.playing = false; return false; }
  return true;
}
export function isMotionKind(block) { return !!block && MOTION_KINDS.has(block.kind); }
/** Servo: % → úhel ve stupních (mezi mezními úhly). */
/** Desetinný oddělovač podle jazyka stránky (EN tečka, CZ čárka). */
export function decSep() {
  try { return typeof LANG !== "undefined" && LANG === "en" ? "." : ","; } catch (e) { return ","; }
}
export function servoAngle(block, pct) {
  const lo = Number(block.angleMin != null ? block.angleMin : 0);
  const hi = Number(block.angleMax != null ? block.angleMax : 180);
  return lo + (hi - lo) * clamp(Number(pct) || 0, 0, 100) / 100;
}
/** Servo: úhel → %. */
export function servoPct(block, angle) {
  const lo = Number(block.angleMin != null ? block.angleMin : 0);
  const hi = Number(block.angleMax != null ? block.angleMax : 180);
  if (hi <= lo) return 0;
  return clamp((Number(angle) - lo) / (hi - lo) * 100, 0, 100);
}
/** Spínač nastavený na impulz (cvaknutí) místo trvalého zapnutí. */
export function isPulseOut(block) { return !!block && block.kind === "digital_out" && Number(block.pulseMs) > 0; }
/** Délka impulzu jako ve firmwaru: 0 = trvale, jinak 100–60000 ms. */
export function clampPulseMs(ms) {
  const v = Math.round(Number(ms) || 0);
  return v <= 0 ? 0 : Math.min(60000, Math.max(100, v));
}
/** Spínač „vypnout sám po“: 0 = drží, dokud ho nevypneš; jinak 1 s až 24 h (jako firmware). */
export function clampAutoOffSec(s) {
  const v = Math.round(Number(s) || 0);
  return v <= 0 ? 0 : Math.min(86400, Math.max(1, v));
}
/** Roleta: doba jízdy 2–300 s, poloha 0–100 % (0 = zavřeno). */
export function normalizeCover(b) {
  b.travel = clamp(Number(b.travel) || 20, 2, 300);
  b.manualValue = clamp(Number(b.manualValue) || 0, 0, 100);
  b.activeLow = !!b.activeLow;
  return b;
}
/** Sjednotí pole serva (stejné meze jako firmware). */
export function normalizeServo(b) {
  b.rangeDeg = clamp(Number(b.rangeDeg) || 180, 90, 360);
  b.angleMin = clamp(Number(b.angleMin) || 0, 0, b.rangeDeg);
  b.angleMax = clamp(b.angleMax == null ? b.rangeDeg : Number(b.angleMax), 0, b.rangeDeg);
  if (b.angleMax < b.angleMin) { const t = b.angleMin; b.angleMin = b.angleMax; b.angleMax = t; }
  b.usMin = Math.round(clamp(Number(b.usMin) || 500, 300, 1500));
  b.usMax = Math.round(clamp(Number(b.usMax) || 2500, 1500, 2800));
  b.speed = clamp(Number(b.speed) || 0, 0, 2000);
  b.relax = !!b.relax;
  b.manualValue = clamp(Number(b.manualValue) || 0, 0, 100);
  return b;
}

export const PRESETS = [
  {
    id: "day-curve",
    group: "Výstupy",
    name: "Denní křivka",
    text: "Ráno náběh, přes den stálá hodnota, večer pokles.",
    block: {
      kind: "pwm_curve",
      name: "Denní křivka",
      appearance: "graf",
      pin: 4,
      freq: 5000,
      invert: false,
      manual: false,
      manualValue: 0,
      points: [
        { t: 360, v: 0 },
        { t: 720, v: 100 },
        { t: 1080, v: 100 },
        { t: 1260, v: 0 }
      ]
    }
  },
  {
    id: "day-long",
    group: "Výstupy",
    name: "Světlo přes den",
    text: "Od 8 do 20 hodin naplno, jinak zhasnuto.",
    block: {
      kind: "pwm_curve",
      name: "Světlo přes den",
      appearance: "graf",
      pin: 4,
      freq: 5000,
      invert: false,
      manual: false,
      manualValue: 0,
      points: [
        { t: 480, v: 0 },
        { t: 510, v: 100 },
        { t: 1200, v: 100 },
        { t: 1230, v: 0 }
      ]
    }
  },
  {
    id: "manual-pwm",
    group: "Výstupy",
    name: "Ruční PWM",
    text: "Posuvník. Automatika je vypnutá, dokud ji nezapneš.",
    block: {
      kind: "pwm_curve",
      name: "Ruční PWM",
      appearance: "posuvnik",
      pin: 4,
      freq: 5000,
      invert: false,
      manual: true,
      manualValue: 50,
      points: [
        { t: 0, v: 50 }
      ]
    }
  },
  {
    id: "board-rgb",
    group: "Signál",
    name: "Signalní LED desky",
    text: "Adresovatelná WS2812 na desce — ovládáš ji indexem (adresou) pixelu a barvou, jako NeoPixel.",
    block: {
      kind: "board_rgb",
      name: "Signalní LED",
      appearance: "swatch",
      pin: BOARD_RGB_PIN,
      r: 64,
      g: 128,
      b: 255,
      brightness: 100,
      rgbEffect: "solid",
      rgbBlinkMs: 500,
      pixelCount: 1,
      pixelIndex: 0,
      rgbAll: false,
      manual: true,
      pinned: true
    }
  },
  {
    id: "temp-pwm",
    group: "Výstupy",
    name: "Výkon podle teploty",
    text: "Čím větší teplota, tím vyšší výkon. Třeba ventilátor.",
    block: {
      kind: "pwm_map",
      name: "Podle teploty",
      appearance: "cislo",
      pin: 4,
      freq: 5000,
      invert: false,
      manual: false,
      manualValue: 0,
      input: "",
      inMin: 22,
      inMax: 32,
      outMin: 0,
      outMax: 100
    }
  },
  {
    id: "switch",
    group: "Výstupy",
    name: "Spínač",
    text: "Zapnout a vypnout ručně.",
    block: {
      kind: "digital_out",
      name: "Spínač",
      appearance: "spinac",
      pin: 5,
      on: false,
      activeLow: false,
      bootOff: true
    }
  },
  {
    id: "work-hours",
    group: "Automatizace",
    name: "Pracovní doba",
    text: "Sepnuto každý den od 8:00 do 17:00.",
    block: {
      kind: "digital_schedule",
      name: "Pracovní doba",
      appearance: "spinac",
      pin: 5,
      on: false,
      manual: false,
      activeLow: false,
      windows: [{ start: 480, end: 1020 }]
    }
  },
  {
    id: "night-hours",
    group: "Automatizace",
    name: "Noční interval",
    text: "Sepnuto od 22:00 do 6:00 přes půlnoc.",
    block: {
      kind: "digital_schedule",
      name: "Noční interval",
      appearance: "spinac",
      pin: 5,
      on: false,
      manual: false,
      activeLow: false,
      windows: [{ start: 1320, end: 360 }]
    }
  },
  {
    id: "two-windows",
    group: "Automatizace",
    name: "Ráno a večer",
    text: "Dva úseky: 6:30–8:00 a 18:00–22:30.",
    block: {
      kind: "digital_schedule",
      name: "Ráno a večer",
      appearance: "spinac",
      pin: 5,
      on: false,
      manual: false,
      activeLow: false,
      windows: [
        { start: 390, end: 480 },
        { start: 1080, end: 1350 }
      ]
    }
  },
  {
    id: "heat",
    group: "Automatizace",
    name: "Topení",
    text: "Zapne výstup pod cílem a vypne nad ním. S hysterezí.",
    block: {
      kind: "thermostat",
      name: "Topení",
      appearance: "termostat",
      pin: 5,
      input: "",
      mode: "heat",
      target: 24,
      hysteresis: 0.5,
      tmin: 5,
      tmax: 40,
      activeLow: false
    }
  },
  {
    id: "cool",
    group: "Automatizace",
    name: "Chlazení",
    text: "Zapne výstup nad cílem a vypne pod ním.",
    block: {
      kind: "thermostat",
      name: "Chlazení",
      appearance: "termostat",
      pin: 5,
      input: "",
      mode: "cool",
      target: 25,
      hysteresis: 0.5,
      tmin: 5,
      tmax: 40,
      activeLow: false
    }
  },
  {
    id: "sim-temp",
    group: "Čidla",
    name: "Simulovaná teplota",
    text: "Umělá teplota s dvouminutovou vlnou. Na zkoušku bez čidla.",
    block: {
      kind: "temperature",
      name: "Teplota",
      appearance: "cislo",
      pin: -1,
      source: "sim",
      offset: 0
    }
  },
  {
    id: "ds-temp",
    group: "Čidla",
    name: "Teploměr DS18B20",
    text: "Digitální teploměr na jednom vodiči.",
    block: {
      kind: "temperature",
      name: "Teploměr",
      appearance: "budik",
      pin: 6,
      source: "ds18b20",
      offset: 0
    }
  },
  {
    id: "ble-temp", group: "Čidla", name: "Bluetooth teploměr",
    text: "Bezdrátový teploměr na baterku (Xiaomi s pvvx, BTHome, Govee). Žádné dráty — v nastavení karty ho najdeš tlačítkem Najít.",
    block: sensorBlock("Teplota BLE", "ble", -1, { metric: "temp", bleAddr: "", place: "room" })
  },
  {
    id: "ble-hum", group: "Čidla", name: "Bluetooth vlhkoměr",
    text: "Vlhkost ze stejného Bluetooth teploměru — vyber v kartě stejnou adresu jako u teploty.",
    block: sensorBlock("Vlhkost BLE", "ble", -1, { metric: "hum", bleAddr: "", place: "room" })
  },
  {
    id: "espnow-remote", group: "Čidla", name: "Čidlo z jiné desky",
    text: "Teplota nebo jiná hodnota z druhé desky Plugo přes ESP-NOW — bez routeru. V kartě ji najdeš tlačítkem Najít.",
    block: sensorBlock("Z jiné desky", "espnow", -1, { metric: "temp", remote: "", place: "outside" })
  },
  {
    id: "dht22-temp",
    group: "Čidla",
    name: "DHT22 teplota",
    text: "Teplota z DHT22. Vlhkost přidej zvlášť, pin může zůstat stejný.",
    block: sensorBlock("DHT22 teplota", "dht22", 7, { metric: "temp" })
  },
  {
    id: "dht22-hum",
    group: "Čidla",
    name: "DHT22 vlhkost",
    text: "Vlhkost z DHT22. Pin nech stejný jako u teploty.",
    block: sensorBlock("DHT22 vlhkost", "dht22", 7, { metric: "hum" })
  },
  {
    id: "dht11-temp",
    group: "Čidla",
    name: "DHT11 teplota",
    text: "Teplota z DHT11. Vlhkost je samostatná karta na stejném pinu.",
    block: sensorBlock("DHT11 teplota", "dht11", 7, { metric: "temp" })
  },
  {
    id: "dht11-hum",
    group: "Čidla",
    name: "DHT11 vlhkost",
    text: "Vlhkost z DHT11.",
    block: sensorBlock("DHT11 vlhkost", "dht11", 7, { metric: "hum" })
  },
  {
    id: "sht31-temp",
    group: "Čidla",
    name: "SHT31 teplota",
    text: "Teplota po I2C, adresa 0x44 nebo 0x45. SDA a SCL sdílí všechna I2C čidla i displej.",
    block: sensorBlock("SHT31 teplota", "sht31", 8, { metric: "temp", pin2: 9 })
  },
  {
    id: "sht31-hum",
    group: "Čidla",
    name: "SHT31 vlhkost",
    text: "Vlhkost z SHT31. Běží na stejné I2C sběrnici.",
    block: sensorBlock("SHT31 vlhkost", "sht31", 8, { metric: "hum", pin2: 9 })
  },
  {
    id: "ph",
    group: "Čidla",
    name: "pH",
    text: "PH-4502C: Po 0–5 V, pH 0–14. Kalibrace dvěma body (napětí v pufru pH 4 a pH 7). Pin Po na analogový pin.",
    block: sensorBlock("pH", "ph", 1, { v4: 3, v7: 2.5, kh: 0 })
  },
  {
    id: "tds",
    group: "Čidla",
    name: "TDS",
    text: "Gravity SEN0244: 0–1000 ppm (±10 % F.S. @ 25 °C), výstup 0–2,3 V. Kalibrace koeficientem k (typicky 707 ppm). Teplota z teploměru, jinak 25 °C.",
    block: sensorBlock("TDS", "tds", 2, { scale: 1 })
  },
  {
    id: "ntc",
    group: "Čidla",
    name: "Teplota modulu pH",
    text: "NTC 10 kΩ / β≈3950 z vývodu To na PH-4502C. Rozsah cca −20…80 °C. Pin na analogový pin.",
    block: sensorBlock("Teplota modulu", "ntc", 10, { metric: "temp" })
  },
  {
    id: "bh1750",
    group: "Čidla",
    name: "BH1750 světlo",
    text: "BH1750FVI: 1–65535 lx (I2C 0x23/0x5C). Násobič jen pro korekci okénka.",
    block: sensorBlock("Světlo", "bh1750", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "veml7700",
    group: "Čidla",
    name: "VEML7700 světlo",
    text: "VEML7700: 0–140000 lx (I2C 0x10). Násobič jen pro korekci okénka.",
    block: sensorBlock("Světlo VEML", "veml7700", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "vl53l0x",
    group: "Čidla",
    name: "VL53L0X vzdálenost",
    text: "VL53L0X: ToF cca 2–200 cm (I2C 0x29). Na sběrnici jen jedno ToF čidlo.",
    block: sensorBlock("Vzdálenost", "vl53l0x", 8, { pin2: 9 })
  },
  {
    id: "vl53l1x",
    group: "Čidla",
    name: "VL53L1X vzdálenost",
    text: "VL53L1X: ToF delší dosah cca 2–400 cm (I2C 0x29).",
    block: sensorBlock("Vzdálenost L1", "vl53l1x", 8, { pin2: 9 })
  },
  {
    id: "as7341",
    group: "Čidla",
    name: "AS7341 PAR",
    text: "AS7341 (I2C 0x39): spektrum → odhad PAR (µmol/m²/s). Násobič srovnej s PAR metrem.",
    block: sensorBlock("PAR", "as7341", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "bme280-temp", group: "Čidla", name: "BME280 teplota",
    text: "Malá meteostanice na I²C (0x76/0x77). Vlhkost a tlak přidej jako další karty na stejné sběrnici.",
    block: sensorBlock("Teplota BME280", "bme280", 8, { pin2: 9, metric: "temp" })
  },
  {
    id: "bme280-hum", group: "Čidla", name: "BME280 vlhkost",
    text: "Vlhkost vzduchu z BME280 (BMP280 vlhkost neumí).",
    block: sensorBlock("Vlhkost BME280", "bme280", 8, { pin2: 9, metric: "hum" })
  },
  {
    id: "bme280-press", group: "Čidla", name: "BME280 tlak",
    text: "Tlak vzduchu v hPa — klesá před deštěm.",
    block: sensorBlock("Tlak vzduchu", "bme280", 8, { pin2: 9, metric: "press" })
  },
  {
    id: "scd40-co2", group: "Čidla", name: "CO₂ (SCD40)",
    text: "Skutečné CO₂ v ppm. Nad 1000 ppm je čas vyvětrat. I²C 0x62.",
    block: sensorBlock("CO₂", "scd40", 8, { pin2: 9, metric: "value", place: "room" })
  },
  {
    id: "scd40-temp", group: "Čidla", name: "SCD40 teplota",
    text: "Teplota ze stejného čidla SCD40.",
    block: sensorBlock("Teplota SCD40", "scd40", 8, { pin2: 9, metric: "temp" })
  },
  {
    id: "scd40-hum", group: "Čidla", name: "SCD40 vlhkost",
    text: "Vlhkost ze stejného čidla SCD40.",
    block: sensorBlock("Vlhkost SCD40", "scd40", 8, { pin2: 9, metric: "hum" })
  },
  {
    id: "ina219-curr", group: "Čidla", name: "INA219 proud",
    text: "Proud v mA (do ±3,2 A). Napětí a výkon přidej jako další karty.",
    block: sensorBlock("Proud", "ina219", 8, { pin2: 9, metric: "curr" })
  },
  {
    id: "ina219-volt", group: "Čidla", name: "INA219 napětí",
    text: "Napětí do 26 V — třeba stav baterie.",
    block: sensorBlock("Napětí baterie", "ina219", 8, { pin2: 9, metric: "volt" })
  },
  {
    id: "ina219-power", group: "Čidla", name: "INA219 výkon",
    text: "Okamžitý výkon v mW.",
    block: sensorBlock("Výkon", "ina219", 8, { pin2: 9, metric: "power" })
  },
  {
    id: "soil", group: "Čidla", name: "Vlhkost půdy",
    text: "Kapacitní čidlo do květináče. 0 % = sucho, 100 % = ve vodě. Na analogový pin.",
    block: sensorBlock("Vlhkost půdy", "soil", 4, { v4: 2.8, v7: 1.3, place: "plant" })
  },
  {
    id: "mq", group: "Čidla", name: "Plyn / kouř (MQ)",
    text: "MQ-2 / MQ-135: relativní míra plynu nebo kouře v %. Na analogový pin.",
    block: sensorBlock("Kvalita vzduchu", "mq", 5, { scale: 1 })
  },
  {
    id: "clap", group: "Čidla", name: "Zvuk – tlesknutí (KY-037 / KY-038)",
    text: "Výstup DO: ano/ne, když je hlasitěji než mez nastavená trimrem.",
    block: { kind: "binary_sensor", name: "Tlesknutí", appearance: "kompakt", pin: 9, invert: false, source: "clap" }
  },
  {
    id: "sound", group: "Čidla", name: "Hlasitost (KY-037 / KY-038)",
    text: "Mikrofon s výstupem AO: jak hlasitě je kolem, 0–100 %. Tlesknutí ano/ne je karta „Zvuk – tlesknutí“.",
    block: sensorBlock("Hlasitost", "sound", 6, { scale: 1 })
  },
  {
    id: "ky039", group: "Čidla", name: "Tep (KY-039)",
    text: "Tep z prstu v úderech za minutu. Na pokusy, ne jako zdravotní přístroj.",
    block: sensorBlock("Tep", "pulse", 7, {})
  },
  {
    id: "ky013", group: "Čidla", name: "Teploměr NTC (KY-013 / KY-028)",
    text: "Modul s termistorem 10 kΩ na analogový pin (u KY-028 výstup AO). Rozsah −20…80 °C.",
    block: sensorBlock("Teplota", "ntc", 8, { metric: "temp", mode: "vcc" })
  },
  {
    id: "joystick-x", group: "Vstupy", name: "Joystick osa X (KY-023)",
    text: "Páčka doleva/doprava −100…100 %. Osu Y přidej jako druhou kartu, stisk jako Tlačítko.",
    block: sensorBlock("Joystick X", "joystick", 1, { invert: false })
  },
  {
    id: "joystick-y", group: "Vstupy", name: "Joystick osa Y (KY-023)",
    text: "Páčka nahoru/dolů −100…100 %.",
    block: sensorBlock("Joystick Y", "joystick", 2, { invert: false })
  },
  {
    id: "ir-rx", group: "Vstupy", name: "IR přijímač (KY-022)",
    text: "Tlačítka z dálkového ovládání (NEC). Karta ukazuje kód drženého tlačítka.",
    block: sensorBlock("Dálkové ovládání", "ir", 21, {})
  },
  {
    id: "hx711", group: "Čidla", name: "Váha (HX711)",
    text: "Tenzometr + převodník HX711. Po zapojení vynuluj (tára) a nastav násobič.",
    block: sensorBlock("Váha", "hx711", 15, { pin2: 16, scale: 400, kh: 0 })
  },
  {
    id: "hcsr04", group: "Čidla", name: "Ultrazvuk HC-SR04",
    text: "Vzdálenost 2–400 cm — hladina v nádrži, parkování. Trig + Echo.",
    block: sensorBlock("Vzdálenost", "hcsr04", 17, { pin2: 18 })
  },
  {
    id: "srf05", group: "Čidla", name: "Ultrazvuk SRF05",
    text: "Vzdálenost 3–400 cm, přesnější než HC-SR04. Trig + Echo, pin MODE (OUT) nech nezapojený.",
    block: sensorBlock("Vzdálenost", "hcsr04", 17, { pin2: 18 })
  },
  {
    id: "encoder", group: "Vstupy", name: "Otočný knoflík",
    text: "KY-040: točením nastavíš číslo (jas, teplotu, rychlost), stiskem zapneš / vypneš.",
    block: sensorBlock("Knoflík", "encoder", 4, { pin2: 5, pin3: -1, inMin: 0, inMax: 100, scale: 5, offset: 50, v4: 4, invert: false })
  },
  {
    id: "pzem-power", group: "Čidla", name: "Elektroměr PZEM-004T (230 V)",
    text: "Výkon spotřebiče ve W; napětí, proud a kWh jako další karty.",
    block: sensorBlock("Výkon", "pzem", 15, { pin2: 16, metric: "power" })
  },
  {
    id: "pms5003", group: "Čidla", name: "Prach PM2,5 (PMS5003)",
    text: "Jemný prach ve vzduchu v µg/m³ — smog, kouř.",
    block: sensorBlock("Prach PM2,5", "pms5003", 38, { pin2: 39, metric: "value" })
  },
  {
    id: "ld2410-dist", group: "Čidla", name: "Radar LD2410 (vzdálenost)",
    text: "Jak daleko je člověk (cm) — i když sedí v klidu.",
    block: sensorBlock("Vzdálenost osoby", "ld2410", 40, { pin2: 41, metric: "value" })
  },
  {
    id: "max31855", group: "Čidla", name: "Termočlánek K (MAX31855)",
    text: "Teplota až 1300 °C — pec, udírna, gril.",
    block: sensorBlock("Teplota pece", "max31855", 13, { pin2: 12, pin3: 11, metric: "temp" })
  },
  {
    id: "max31865", group: "Čidla", name: "PT100 (MAX31865)",
    text: "Přesný teploměr −200…600 °C — bojler, kotel.",
    block: sensorBlock("Teplota kotle", "max31865", 13, { pin2: 12, pin3: 10, pin4: 11, kh: 430, metric: "temp" })
  },
  {
    id: "level-press", group: "Čidla", name: "Tlaková hladina (0–5 V)",
    text: "Ponorná sonda — výška vody v nádrži nebo studni v cm.",
    block: sensorBlock("Hladina", "level", 4, { v7: 0.33, v4: 3, kh: 100 })
  },
  {
    id: "do", group: "Čidla", name: "Rozpuštěný kyslík (DO)",
    text: "Kyslík ve vodě v mg/l — ryby, jezírko.",
    block: sensorBlock("Kyslík", "do", 5, { v4: 1.3, kh: 25 })
  },
  {
    id: "winddir", group: "Čidla", name: "Směrovka větru",
    text: "Odkud fouká — 16 směrů (S, SV, V…).",
    block: sensorBlock("Směr větru", "winddir", 6, { offset: 0 })
  },
  {
    id: "ltr390", group: "Čidla", name: "UV index (LTR390)",
    text: "UV záření — kdy vyměnit UV zářivku v teráriu.",
    block: sensorBlock("UV", "ltr390", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "ina226-volt", group: "Čidla", name: "INA226 napětí",
    text: "Přesné napětí do 36 V — solár, baterie.",
    block: sensorBlock("Napětí", "ina226", 8, { pin2: 9, metric: "volt" })
  },
  {
    id: "jsn-sr04t", group: "Čidla", name: "Vodotěsný dálkoměr JSN-SR04T",
    text: "Ultrazvuk do vlhka — hladina v sudu, studni, jímce. Měří od 25 cm.",
    block: sensorBlock("Hladina", "hcsr04", 17, { pin2: 18 })
  },
  {
    id: "optical", group: "Vstupy", name: "Optická hladina (IR)",
    text: "Skleněný hrot — přesné doplňování vody v akváriu.",
    block: { kind: "binary_sensor", name: "Hladina", appearance: "kompakt", pin: 42, invert: false, source: "optical" }
  },
  {
    id: "rain", group: "Čidla", name: "Srážkoměr",
    text: "Překlápěcí miska — kolik napršelo (mm) a jak silně prší.",
    block: sensorBlock("Srážky", "counter", 14, { scale: 3.03, metric: "total", mode: "rain" })
  },
  {
    id: "wind", group: "Čidla", name: "Anemometr (vítr)",
    text: "Miskový větroměr s jazýčkem — rychlost větru v m/s.",
    block: sensorBlock("Vítr", "counter", 14, { scale: 3.03, metric: "min", mode: "wind" })
  },
  {
    id: "orp", group: "Čidla", name: "ORP sonda (redox)",
    text: "Redoxní potenciál vody v mV — akvárium, jezírko, bazén.",
    block: sensorBlock("ORP", "orp", 1, { offset: 0 })
  },
  {
    id: "ec", group: "Čidla", name: "EC (vodivost vody)",
    text: "Vodivost v µS/cm, i salinita — mořské akvárium, hydroponie.",
    block: sensorBlock("Vodivost", "ec", 2, { scale: 1 })
  },
  {
    id: "sht4x-temp", group: "Čidla", name: "SHT4x teplota",
    text: "SHT40/41/45 — přesný teploměr na I²C (nástupce SHT31).",
    block: sensorBlock("Teplota", "sht4x", 8, { metric: "temp", pin2: 9 })
  },
  {
    id: "sht4x-hum", group: "Čidla", name: "SHT4x vlhkost",
    text: "SHT40/41/45 — přesný vlhkoměr na I²C.",
    block: sensorBlock("Vlhkost", "sht4x", 8, { metric: "hum", pin2: 9 })
  },
  {
    id: "bmp280-press", group: "Čidla", name: "BMP280 tlak",
    text: "Levné čidlo tlaku vzduchu a teploty (bez vlhkosti).",
    block: sensorBlock("Tlak", "bme280", 8, { metric: "press", pin2: 9 })
  },
  {
    id: "scd41-co2", group: "Čidla", name: "CO₂ (SCD41)",
    text: "Skutečné CO₂ ve vzduchu (NDIR) — kdy vyvětrat.",
    block: sensorBlock("CO₂", "scd40", 8, { metric: "value", pin2: 9 })
  },
  {
    id: "contactless", group: "Vstupy", name: "Bezkontaktní hladina",
    text: "XKC-Y25 zvenku na nádobě — pozná vodu přes stěnu.",
    block: { kind: "binary_sensor", name: "Hladina", appearance: "kompakt", pin: 41, invert: false, source: "contactless" }
  },
  {
    id: "counter", group: "Čidla", name: "Čítač pulzů",
    text: "Počítá impulzy — vodoměr, anemometr, srážkoměr, otáčky. Ukáže celkem i za minutu.",
    block: sensorBlock("Čítač", "counter", 14, { scale: 1, metric: "min" })
  },
  {
    id: "s0meter", group: "Čidla", name: "Elektroměr (S0)",
    text: "Výstup S0 elektroměru (1000 imp/kWh) — ukáže okamžitý příkon v kW.",
    block: sensorBlock("Příkon", "counter", 14, { scale: 1000, metric: "hour" })
  },
  {
    id: "flow", group: "Čidla", name: "Průtokoměr vody",
    text: "YF-S201: litry za minutu a kolik vody proteklo.",
    block: sensorBlock("Průtok vody", "flow", 21, { scale: 450 })
  },
  {
    id: "pir", group: "Vstupy", name: "Pohybové čidlo (PIR)",
    text: "HC-SR501: pozná pohyb člověka v místnosti.",
    block: { kind: "binary_sensor", name: "Pohyb", appearance: "kompakt", pin: 38, invert: false, source: "pir" }
  },
  {
    id: "radar", group: "Vstupy", name: "Přítomnost (radar)",
    text: "LD2410 — pozná i člověka v klidu. Výstup OUT na GPIO.",
    block: { kind: "binary_sensor", name: "Přítomnost", appearance: "kompakt", pin: 39, invert: false, source: "radar" }
  },
  {
    id: "leak", group: "Vstupy", name: "Únik vody",
    text: "Destička na podlaze — při kontaktu s vodou zahlásí poplach.",
    block: { kind: "binary_sensor", name: "Únik vody", appearance: "kompakt", pin: 40, invert: true, source: "leak" }
  },
  {
    id: "door", group: "Vstupy", name: "Dveře / okno",
    text: "Jazýčkový kontakt s magnetem: otevřeno / zavřeno.",
    block: { kind: "binary_sensor", name: "Dveře", appearance: "kompakt", pin: 41, invert: false, source: "door" }
  },
  {
    id: "button", group: "Vstupy", name: "Tlačítko",
    text: "Tlačítko mezi GPIO a GND.",
    block: { kind: "binary_sensor", name: "Tlačítko", appearance: "kompakt", pin: 42, invert: true, source: "button" }
  },
  {
    id: "float", group: "Vstupy", name: "Plovák (hladina)",
    text: "Plovákový spínač v nádrži — hlídá dost vody.",
    block: { kind: "binary_sensor", name: "Hladina", appearance: "kompakt", pin: 47, invert: true, source: "float" }
  },
  {
    id: "notify", group: "Upozornění", name: "Zpráva na mobil",
    text: "Pošle ti upozornění do telefonu (ntfy, Telegram). Zapneš ho z automatizace: „Když … tak pošli zprávu“.",
    block: { kind: "notify", name: "Zpráva na mobil", appearance: "kompakt", pin: -1, service: "ntfy", target: "", token: "", text: "{nazev}: {hodnota}", cooldown: 10, input: "" }
  },
  {
    id: "pcf8574",
    group: "Výstupy",
    name: "I2C expandér PCF8574",
    text: "8 digitálních kanálů na I2C (adresa 0x20–0x27). SDA/SCL sdílej s ostatními I2C prvky.",
    block: {
      kind: "i2c_expander",
      name: "Expandér 8574",
      appearance: "kompakt",
      source: "pcf8574",
      pin: 8,
      pin2: 9,
      offset: 32
    }
  },
  {
    id: "pcf8575",
    group: "Výstupy",
    name: "I2C expandér PCF8575",
    text: "16 digitálních kanálů na I2C (adresa 0x20–0x27).",
    block: {
      kind: "i2c_expander",
      name: "Expandér 8575",
      appearance: "kompakt",
      source: "pcf8575",
      pin: 8,
      pin2: 9,
      offset: 32
    }
  },
  {
    id: "pulse",
    group: "Výstupy",
    name: "Impulz (vrata, zvonek)",
    text: "Relé sepne jen na chvilku — jako stisk tlačítka. Pro garážová vrata, bránu, zvonek nebo bistabilní relé.",
    block: { kind: "digital_out", name: "Vrata", appearance: "spinac", pin: 5, on: false, activeLow: false, pulseMs: 500 }
  },
  {
    id: "ir-tx", group: "Výstupy", name: "IR vysílač (KY-005)",
    text: "Pošle kód jako dálkové ovládání (NEC) — zapne televizor, LED pásek, klimatizaci s NEC ovladačem. Kód opíšeš z karty IR přijímače.",
    block: { kind: "digital_out", name: "IR ovladač", appearance: "spinac", pin: 4, on: false, activeLow: false, pulseMs: 300, source: "ir", irAddr: 0, irCmd: 0 }
  },
  {
    id: "ky019", group: "Výstupy", name: "Relé KY-019 (5 V)",
    text: "Modul s relé SRD-05VDC a tranzistorem. Napájení 5 V, řídí se z pinu 3,3 V.",
    block: { kind: "digital_out", name: "Relé", appearance: "spinac", pin: 5, on: false, activeLow: false, source: "ky019" }
  },
  {
    id: "stepper",
    group: "Pohyb",
    name: "Krokový motor (A4988 / TMC2208)",
    text: "Přesný posuv na zadané místo — šoupátko, posuvná osa, dávkovač. Volitelně najede na koncák nuly.",
    block: { kind: "stepper", name: "Posuv", appearance: "osa", pin: 15, pin2: 16, pin3: -1, pin4: -1, stepCount: 3200, speed: 800, accel: 1600, manualValue: 0, relax: false, invert: false }
  },
  {
    id: "motor",
    group: "Pohyb",
    name: "DC motor (H-můstek)",
    text: "Obyčejný motorek přes L298N / DRV8833 — otáčky dopředu i dozadu, plynulý rozjezd.",
    block: { kind: "motor", name: "Motor", appearance: "vrtule", pin: 12, pin2: 13, mode: "in1in2", freq: 1000, travel: 1, manualValue: 0, invert: false }
  },
  {
    id: "buzzer",
    group: "Signál",
    name: "Bzučák",
    text: "Pípne, zahraje ding-dong nebo spustí poplach, když to automatizace řekne.",
    block: { kind: "buzzer", name: "Bzučák", appearance: "kompakt", pin: 4, passive: false, freq: 2700, mode: "pip" }
  },
  {
    id: "cover",
    group: "Pohyb",
    name: "Roleta / žaluzie",
    text: "Dvě relé NAHORU a DOLŮ (nikdy obě najednou). Otevře na zvolená procenta podle doby jízdy.",
    block: { kind: "cover", name: "Roleta", appearance: "okno", pin: 10, pin2: 11, travel: 20, manualValue: 100, activeLow: false }
  },
  {
    id: "servo",
    group: "Pohyb",
    name: "Servo motor",
    text: "Natočí páčku na zvolený úhel — klapka, ventil, krmítko, zámek. Signál z jednoho pinu, napájení 5 V zvlášť.",
    block: { kind: "servo", name: "Servo", appearance: "poloha", pin: 7, manualValue: 50, angleMin: 0, angleMax: 180, rangeDeg: 180, usMin: 500, usMax: 2500, speed: 90, relax: false }
  },
  {
    id: "doser",
    group: "Výstupy",
    name: "Dávkovač",
    text: "Kalibrované čerpadlo (ml/s), denní limit a historie dávek. GPIO nebo kanál expandéru.",
    block: {
      kind: "doser",
      name: "Dávkovač",
      appearance: "cislo",
      pin: 6,
      scale: 1.2,
      kh: 200,
      activeLow: false
    }
  },
  {
    id: "aht10",
    group: "Čidla",
    name: "AHT10 teplota/vlhkost",
    text: "AHT10 na I2C 0x38 — teplota a vlhkost.",
    block: sensorBlock("AHT10", "aht10", 8, { pin2: 9, metric: "temp" })
  },
  {
    id: "htu21",
    group: "Čidla",
    name: "HTU21 vlhkost",
    text: "HTU21/HTU21D na I2C 0x40.",
    block: sensorBlock("HTU21", "htu21", 8, { pin2: 9 })
  },
  {
    id: "ds3231",
    group: "Čidla",
    name: "RTC DS3231",
    text: "Přesný čas na I2C 0x68 — má přednost před NTP, když je na sběrnici.",
    block: sensorBlock("RTC DS3231", "ds3231", 8, { pin2: 9, metric: "temp" })
  },
  {
    id: "tm1637",
    group: "Displej",
    name: "TM1637 4 číslice",
    text: "Sedmisegment na CLK/DIO. Zobrazí první vybraný řádek.",
    block: {
      kind: "display",
      name: "TM1637",
      appearance: "cislo",
      pin: 4,
      pin2: 5,
      source: "tm1637",
      members: []
    }
  },
  {
    id: "lcd1602",
    group: "Displej",
    name: "LCD 1602 I2C",
    text: "HD44780 16×2 přes I2C backpack.",
    block: {
      kind: "display",
      name: "LCD 1602",
      appearance: "cislo",
      pin: 8,
      pin2: 9,
      source: "lcd1602",
      members: []
    }
  },
  {
    id: "st7735",
    group: "Displej",
    name: "TFT ST7735",
    text: "Barevný TFT — základní náhled přes sériový log (SPI stub).",
    block: {
      kind: "display",
      name: "ST7735",
      appearance: "cislo",
      pin: 4,
      pin2: 5,
      source: "st7735",
      members: []
    }
  },
  {
    id: "oled",
    group: "Displej",
    name: "OLED 128×64",
    text: "Malý displej na I2C, adresa 0x3C. Vybereš, které karty má ukazovat (až 7 řádků).",
    block: {
      kind: "display",
      name: "Displej",
      appearance: "cislo",
      pin: 8,
      pin2: 9,
      source: "ssd1306",
      members: []
    }
  },
  {
    id: "link",
    group: "Automatizace",
    name: "Automatizace",
    text: "Jedna pojmenovaná věc. Třeba pH nad 7,2 otevře ventil CO2 a pokles ho zavře.",
    block: {
      kind: "rule",
      name: "Automatizace",
      appearance: "veta",
      pin: -1,
      join: "and",
      when: [{ id: "", op: "gt", value: 7.2, not: false }],
      reset: [],
      then: [{ id: "", act: "on", value: 0 }],
      else: [{ id: "", act: "off", value: 0 }]
    }
  },
  {
    id: "pwm-group",
    group: "Výstupy",
    name: "Skupina světel PWM",
    text: "Jedna karta pro více kanálů — graf dne se všemi křivkami, nebo seznam kanálů s GPIO a %. Kanály přidej jako denní křivku / ruční PWM.",
    block: {
      kind: "pwm_group",
      name: "Osvětlení",
      appearance: "graf",
      mode: "scheduled",
      pin: -1,
      members: []
    }
  },
  {
    id: "aquarium-light",
    group: "Výstupy",
    name: "Akvarijní světlo",
    text: "Skupina výstupů s grafem dne — několik barevných kanálů v jedné kartě. Nejdřív přidej denní křivky (bílé, modré, červené…), pak je tu zaškrtni a nastav režim skupiny.",
    block: {
      kind: "pwm_group",
      name: "Akvarijní světlo",
      appearance: "graf",
      mode: "scheduled",
      pinned: true,
      pin: -1,
      members: []
    }
  },
  {
    id: "binary-sensor",
    group: "Vstupy",
    name: "Binární senzor",
    text: "GPIO vstup on/off (spínač, hladina, dveře). Lze invertovat a použít v automatizaci.",
    block: { kind: "binary_sensor", name: "Binární senzor", appearance: "kompakt", pin: 4, invert: false }
  },
  {
    id: "ads1115",
    group: "Vstupy",
    name: "ADS1115",
    text: "I2C ADC hub — kanály mapuj přes Analogový kanál.",
    block: { kind: "ads1115", name: "ADS1115", appearance: "kompakt", pin: 8, pin2: 9, offset: 72 }
  },
  {
    id: "analog-mux",
    group: "Vstupy",
    name: "CD74HC4067",
    text: "Analogový multiplexer 16 kanálů (S0–S3 + SIG).",
    block: { kind: "analog_mux", name: "MUX 4067", appearance: "kompakt", pin: 1, channel: 0 }
  },
  {
    id: "analog-channel",
    group: "Vstupy",
    name: "Analogový kanál",
    text: "Napětí (V) přepočtené na tvoje čísla — z GPIO desky nebo z ADS1115/mux.",
    block: { kind: "analog_channel", name: "Analog", appearance: "cislo", pin: 1, inMin: 0, inMax: 3.3, outMin: 0, outMax: 100 }
  },
  {
    id: "i2c-bus",
    group: "Sběrnice",
    name: "I2C sběrnice",
    text: "Volitelný hub SDA/SCL. Čidla mohou odkazovat busId, nebo mít piny přímo.",
    block: { kind: "i2c_bus", name: "I2C", appearance: "kompakt", pin: 8, pin2: 9 }
  },
  {
    id: "onewire-bus",
    group: "Sběrnice",
    name: "OneWire sběrnice",
    text: "Sdílený OneWire pin pro více DS18B20.",
    block: { kind: "onewire_bus", name: "OneWire", appearance: "kompakt", pin: 6 }
  },
  {
    id: "spi-bus",
    group: "Sběrnice",
    name: "SPI sběrnice",
    text: "SCK/MOSI/MISO hub pro TFT a další SPI.",
    block: { kind: "spi_bus", name: "SPI", appearance: "kompakt", pin: 12, pin2: 11, channel: 13 }
  },
  {
    id: "pixel-strip",
    group: "Signál",
    name: "Pixel strip",
    text: "WS2812/NeoPixel pásek — pin, počet LED, pořadí GRB/RGB. Desková LED = pin 48, count 1.",
    block: {
      kind: "pixel_strip", name: "LED pásek", appearance: "swatch", pin: 48,
      pixelCount: 8, pixelIndex: 0, rgbAll: true, r: 64, g: 128, b: 255, brightness: 40, rgbEffect: "solid", rgbBlinkMs: 500, metric: "grb"
    }
  },
  {
    id: "schedule",
    group: "Automatizace",
    name: "Plánovač",
    text: "Samostatný denní/týdenní plán (bool) pro automatizace a spínače.",
    block: {
      kind: "schedule", name: "Plán", appearance: "kompakt", pin: -1, weekdays: 127,
      windows: [{ start: 480, end: 1200 }]
    }
  }
];

/* ===================================================================
 * Plugo v3 — KATALOG ČIDEL PRO LAIKY
 * Jedno místo s tím, co o každém čidle potřebuje vědět člověk:
 *  - lidský název a k čemu je,
 *  - co měří (metriky, jednotky, rozsah z datasheetu),
 *  - jak se zapojuje (drátky + barvy pro obrázek),
 *  - na jaké I2C adrese se ozývá (automatické hledání),
 *  - co je „normální“ hodnota (verdikt na kartě).
 * =================================================================== */

/** Šablony zapojení: to = "3V3" | "5V" | "GND" | "pin" | "pin2". */
const W = {
  i2c: [
    { label: "VCC", to: "3V3", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "SDA", to: "pin", color: "#3e9bff" },
    { label: "SCL", to: "pin2", color: "#f5c542" }
  ],
  digital: [
    { label: "VCC", to: "3V3", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "OUT", to: "pin", color: "#30c48d" }
  ],
  digital5: [
    { label: "VCC", to: "5V", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "OUT", to: "pin", color: "#30c48d" }
  ],
  analog: [
    { label: "VCC", to: "3V3", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "AOUT", to: "pin", color: "#b57bff" }
  ],
  dht: [
    { label: "VCC (+)", to: "3V3", color: "#e5484d" },
    { label: "DATA", to: "pin", color: "#30c48d" },
    { label: "GND (−)", to: "GND", color: "#3b3f46" }
  ],
  onewire: [
    { label: "VDD (červený)", to: "3V3", color: "#e5484d" },
    { label: "DATA (žlutý)", to: "pin", color: "#f5c542" },
    { label: "GND (černý)", to: "GND", color: "#3b3f46" }
  ],
  relay: [
    { label: "VCC", to: "3V3", color: "#e5484d", note: "podle cívky relé" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "IN", to: "pin", color: "#30c48d" }
  ],
  mosfet: [
    { label: "SIG / PWM", to: "pin", color: "#30c48d" },
    { label: "GND", to: "GND", color: "#3b3f46" }
  ],
  hx711: [
    { label: "VCC", to: "3V3", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "DT (DOUT)", to: "pin", color: "#30c48d" },
    { label: "SCK", to: "pin2", color: "#f5c542" }
  ],
  hcsr04: [
    { label: "VCC", to: "5V", color: "#e5484d" },
    { label: "Trig", to: "pin", color: "#30c48d" },
    { label: "Echo", to: "pin2", color: "#f5c542", note: "přes dělič 1k/2k (5 V → 3,3 V)" },
    { label: "GND", to: "GND", color: "#3b3f46" }
  ],
  encoder: [
    { label: "+ (VCC)", to: "3V3", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "CLK (A)", to: "pin", color: "#30c48d" },
    { label: "DT (B)", to: "pin2", color: "#8AB4FF" },
    { label: "SW (tlačítko)", to: "pin3", color: "#FFB547" }
  ],
  counter: [
    { label: "signál (S0+ / kontakt)", to: "pin", color: "#30c48d" },
    { label: "GND (S0− / kontakt)", to: "GND", color: "#3b3f46" }
  ],
  flow: [
    { label: "červený (+)", to: "5V", color: "#e5484d" },
    { label: "černý (−)", to: "GND", color: "#3b3f46" },
    { label: "žlutý (signál)", to: "pin", color: "#f5c542", note: "přes dělič 10k/20k" }
  ],
  button: [
    { label: "nožička 1", to: "pin", color: "#30c48d" },
    { label: "nožička 2", to: "GND", color: "#3b3f46" }
  ],
  stepper: [
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "STEP", to: "pin", color: "#30c48d" },
    { label: "DIR", to: "pin2", color: "#8AB4FF" }
  ],
  motor: [
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "IN1", to: "pin", color: "#30c48d" },
    { label: "IN2", to: "pin2", color: "#8AB4FF" }
  ],
  motorDir: [
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "PWM", to: "pin", color: "#30c48d" },
    { label: "DIR", to: "pin2", color: "#8AB4FF" }
  ],
  buzzer: [
    { label: "VCC (+)", to: "3V3", color: "#e5484d" },
    { label: "GND (−)", to: "GND", color: "#3b3f46" },
    { label: "I/O (S)", to: "pin", color: "#30c48d" }
  ],
  cover: [
    { label: "VCC", to: "5V", color: "#e5484d" },
    { label: "GND", to: "GND", color: "#3b3f46" },
    { label: "IN1 (NAHORU)", to: "pin", color: "#30c48d" },
    { label: "IN2 (DOLŮ)", to: "pin2", color: "#8AB4FF" }
  ],
  servo: [
    { label: "hnědý / černý (−)", to: "GND", color: "#3b3f46", note: "společná zem se zdrojem" },
    { label: "červený (+)", to: "5V", color: "#e5484d", note: "ze zdroje 5 V, ne z desky" },
    { label: "oranžový / žlutý (signál)", to: "pin", color: "#f5c542" }
  ]
};

const M_TEMP = { unit: "°C", label: "Teplota", min: -40, max: 85, step: 0.1, def: 25, def2: 28 };
const M_HUM = { unit: "%", label: "Vlhkost", min: 0, max: 100, step: 1, def: 50, def2: 70 };

/**
 * SENSOR_SPECS[source] — vše, co UI potřebuje o čidle vědět.
 * bus: "i2c" | "dht" | "analog" | "onewire" | "digital" | "dual" | "pulse"
 * metrics: klíč = block.metric ("temp", "hum", "value", "press", "volt", "curr", "power")
 */
export const SENSOR_SPECS = {
  ds18b20: { name: "DS18B20 teploměr", what: "Vodotěsný teploměr na kabelu — do akvária, bojleru, země.", bus: "onewire", wires: W.onewire, notes: ["Mezi DATA a 3V3 patří rezistor 4,7 kΩ (často už je na modulu)."], metrics: { value: { ...M_TEMP, min: -55, max: 125 } } },
  dht11: { name: "DHT11", what: "Levný modrý teploměr + vlhkoměr do místnosti. Méně přesný.", bus: "dht", wires: W.dht, notes: ["Na holém čidle (4 nožičky) dej 10 kΩ mezi DATA a VCC. Modul na destičce ho už má."], metrics: { temp: { ...M_TEMP, min: 0, max: 50 }, hum: { ...M_HUM, min: 20, max: 90 } } },
  dht22: { name: "DHT22 / AM2302", what: "Bílý teploměr + vlhkoměr, přesnější než DHT11.", bus: "dht", wires: W.dht, notes: ["Na holém čidle dej 10 kΩ mezi DATA a VCC."], metrics: { temp: { ...M_TEMP, max: 80 }, hum: M_HUM } },
  sht31: { name: "SHT31", what: "Přesný teploměr a vlhkoměr na I²C.", bus: "i2c", addrs: [0x44, 0x45], wires: W.i2c, metrics: { temp: { ...M_TEMP, max: 125 }, hum: M_HUM } },
  sht4x: { untested: true, name: "SHT40 / SHT41 / SHT45", what: "Nástupce SHT31 — přesný teploměr a vlhkoměr na I²C, rychlejší a úspornější.", bus: "i2c", addrs: [0x44, 0x45, 0x46], wires: W.i2c, notes: ["Má stejnou adresu 0x44 jako SHT31 — oba najednou na jedné sběrnici nejdou."], metrics: { temp: { ...M_TEMP, max: 125 }, hum: M_HUM } },
  orp: { untested: true, name: "ORP sonda (redox)", what: "Redoxní potenciál vody v mV — jak „čistá“ a okysličená voda je. Akvárium, jezírko, bazén.", bus: "analog", wires: [{ label: "+", to: "5V", color: "#e5484d" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "A", to: "pin", color: "#b57bff", note: "analogový pin" }],
    notes: ["Počítáno pro DFRobot Gravity ORP (SEN0165) napájený z 5 V.", "Kalibrace: ponoř sondu do roztoku 256 mV (nebo 225 mV), počkej, až se hodnota ustálí, a rozdíl zadej jako korekci.", "Sondu nenech vyschnout — mezi měřeními ji drž ve vodě nebo v uchovávacím roztoku."],
    metrics: { value: { unit: "mV", label: "ORP", min: -1300, max: 2000, step: 1, def: 250, def2: 400 } } },
  level: { untested: true, name: "Tlakový snímač hladiny", what: "Ponorná sonda na dně nádrže nebo studny měří tlak vody — z něj výšku hladiny v cm. Spolehlivější než ultrazvuk (nevadí pára ani pěna).", bus: "analog", wires: [{ label: "+", to: "5V", color: "#e5484d", note: "nebo 12–24 V podle sondy" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "OUT", to: "pin", color: "#b57bff", note: "přes dělič 10k/20k (5 V → 3,3 V)" }],
    notes: ["Kupuj verzi s výstupem 0–5 V nebo 0,5–4,5 V (ne 4–20 mA). Výstup MUSÍ jít přes dělič — 5 V by vstup desky zničilo.", "Kalibrace: zapiš napětí při prázdné nádrži, pak při plné a výšku plné hladiny v cm."],
    metrics: { value: { unit: "cm", label: "Výška hladiny", min: 0, max: 5000, step: 1, def: 20, def2: 80 }, pct: { unit: "%", label: "Naplnění", min: 0, max: 100, step: 1, def: 20, def2: 90 } } },
  do: { untested: true, name: "Rozpuštěný kyslík (DO)", what: "Kolik kyslíku je ve vodě (mg/l) — ryby, jezírko, akvaponie.", bus: "analog", wires: [{ label: "+", to: "3V3", color: "#e5484d" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "A", to: "pin", color: "#b57bff", note: "analogový pin" }],
    notes: ["Počítáno pro DFRobot Gravity DO (SEN0237). Teplotu vody vezme z teploměru (jinak 25 °C).", "Sonda potřebuje elektrolyt a membránu — měň podle návodu (asi 1× za 1–2 měsíce).", "Kalibrace: osušenou sondu nech na vzduchu, až se napětí ustálí, a zapiš ho spolu s teplotou."],
    metrics: { value: { unit: "mg/l", label: "Kyslík", min: 0, max: 20, step: 0.1, def: 5, def2: 7 }, pct: { unit: "%", label: "Nasycení kyslíkem", min: 0, max: 200, step: 1, def: 70, def2: 90 } } },
  winddir: { untested: true, name: "Směrovka větru", what: "Odkud fouká vítr — 16 směrů (S, SSV, SV…).", bus: "analog", wires: [{ label: "1", to: "pin", color: "#b57bff", note: "+ odpor 10 kΩ z pinu na 3V3" }, { label: "2", to: "GND", color: "#3b3f46" }],
    notes: ["Pro běžnou směrovku z meteostanic (SparkFun, Misol) — uvnitř jsou jazýčky a odpory.", "Mezi pin a 3V3 dej odpor 10 kΩ. Když ukazuje špatnou stranu, nastav korekci severu."],
    metrics: { value: { unit: "°", label: "Směr větru", min: 0, max: 360, step: 1, def: 180, def2: 270 } } },
  ltr390: { untested: true, name: "UV index (LTR390)", what: "Síla UV záření — terárium (stárnoucí UV zářivka), skleník, opalování.", bus: "i2c", addrs: [0x53], wires: W.i2c, notes: ["UV zářivky do terárií ztrácejí UV dřív, než přestanou svítit — čidlo pozná, kdy ji vyměnit."],
    metrics: { value: { unit: "UVI", label: "UV index", min: 0, max: 15, step: 0.1, def: 3, def2: 6 } } },
  ec: { untested: true, name: "EC (vodivost vody)", what: "Elektrická vodivost — kolik je ve vodě solí a hnojiv. Mořské akvárium, hydroponie, zálivka.", bus: "analog", wires: [{ label: "+", to: "3V3", color: "#e5484d" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "A", to: "pin", color: "#b57bff", note: "analogový pin" }],
    notes: ["Počítáno pro DFRobot Gravity EC K=1 (DFR0300). Teplotu vody vezme z teploměru (jinak 25 °C).", "Kalibrace: roztok 1413 µS/cm — uprav „kalibrační K“, dokud neukáže 1413."],
    metrics: { value: { unit: "µS/cm", label: "Vodivost", min: 0, max: 20000, step: 1, def: 500, def2: 1500 }, ms: { unit: "mS/cm", label: "Vodivost (mS)", min: 0, max: 20, step: 0.01, def: 0.5, def2: 1.5 }, sal: { unit: "‰", label: "Salinita (orientačně)", min: 0, max: 45, step: 0.1, def: 33, def2: 36 } } },
  aht10: { name: "AHT10 / AHT20", what: "Malý levný teploměr a vlhkoměr na I²C.", bus: "i2c", addrs: [0x38], wires: W.i2c, metrics: { temp: M_TEMP, hum: M_HUM } },
  htu21: { name: "HTU21D", what: "Teploměr a vlhkoměr na I²C.", bus: "i2c", addrs: [0x40], wires: W.i2c, metrics: { temp: { ...M_TEMP, max: 125 }, hum: M_HUM } },
  bme280: { name: "BME280", what: "Teplota, vlhkost i tlak vzduchu v jednom — malá meteostanice.", bus: "i2c", addrs: [0x76, 0x77], wires: W.i2c, notes: ["Levné „BMP280“ vypadá stejně, ale vlhkost neumí."], metrics: { temp: M_TEMP, hum: M_HUM, press: { unit: "hPa", label: "Tlak", min: 300, max: 1100, step: 0.1, def: 1000, def2: 1020 } } },
  scd40: { name: "SCD40 / SCD41 (CO₂)", what: "Skutečné CO₂ ve vzduchu — pozná, kdy je potřeba vyvětrat.", bus: "i2c", addrs: [0x62], wires: W.i2c, notes: ["První hodnotu pošle asi po 5 sekundách.", "Kalibruje se samo — jednou týdně potřebuje čerstvý vzduch (vyvětrat)."], metrics: { value: { unit: "ppm", label: "CO₂", min: 400, max: 5000, step: 1, def: 1000, def2: 1500 }, temp: M_TEMP, hum: M_HUM } },
  ds3231: { name: "RTC DS3231 (hodiny)", what: "Přesné hodiny s baterkou — čas drží i bez internetu.", bus: "i2c", addrs: [0x68], wires: W.i2c, metrics: { temp: M_TEMP } },
  bh1750: { name: "BH1750 (světlo)", what: "Měří, kolik je světla (luxy). Pozná den, noc, zataženo.", bus: "i2c", addrs: [0x23, 0x5c], wires: W.i2c, metrics: { value: { unit: "lx", label: "Osvětlení", min: 0, max: 65535, step: 1, def: 300, def2: 1000 } } },
  veml7700: { name: "VEML7700 (světlo)", what: "Citlivý luxmetr, zvládne i přímé slunce.", bus: "i2c", addrs: [0x10], wires: W.i2c, metrics: { value: { unit: "lx", label: "Osvětlení", min: 0, max: 140000, step: 1, def: 300, def2: 1000 } } },
  vl53l0x: { name: "VL53L0X (laserový dálkoměr)", what: "Změří vzdálenost laserem — hladina, přítomnost, otevřené dveře.", bus: "i2c", addrs: [0x29], wires: W.i2c, metrics: { value: { unit: "cm", label: "Vzdálenost", min: 2, max: 200, step: 0.1, def: 30, def2: 100 } } },
  vl53l1x: { name: "VL53L1X (laserový dálkoměr)", what: "Laserový dálkoměr s delším dosahem (až 4 m).", bus: "i2c", addrs: [0x29], wires: W.i2c, metrics: { value: { unit: "cm", label: "Vzdálenost", min: 2, max: 400, step: 0.1, def: 50, def2: 200 } } },
  as7341: { name: "AS7341 (spektrum/PAR)", what: "Měří světlo pro rostliny (PAR).", bus: "i2c", addrs: [0x39], wires: W.i2c, metrics: { value: { unit: "µmol", label: "PAR", min: 0, max: 4000, step: 1, def: 100, def2: 500 } } },
  pzem: { untested: true, name: "Elektroměr PZEM-004T (230 V)", what: "Měří spotřebu spotřebiče na 230 V: výkon, napětí, proud, kWh, frekvenci a účiník. Z výroby kalibrovaný.", bus: "uart",
    wires: [{ label: "5V", to: "5V", color: "#e5484d" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "TX", to: "pin", color: "#30c48d", note: "do RX desky" }, { label: "RX", to: "pin2", color: "#f5c542", note: "z TX desky" }],
    notes: ["⚠️ Svorky modulu a cívka jsou na 230 V. Zapojení do sítě smí dělat jen elektrikář s oprávněním (vyhláška 50). Deska je připojená jen přes 4 bezpečné vodiče TTL.", "Proud měří přes cívku (klešťový transformátor) — tou provlékneš jen fázový vodič.", "Verze v3.0 (100 A s cívkou). Komunikuje rychlostí 9600 Bd."],
    metrics: { power: { unit: "W", label: "Výkon", min: 0, max: 23000, step: 1, def: 1000, def2: 2000 }, volt: { unit: "V", label: "Napětí", min: 80, max: 260, step: 0.1, def: 210, def2: 245 }, curr: { unit: "A", label: "Proud", min: 0, max: 100, step: 0.01, def: 5, def2: 10 }, energy: { unit: "kWh", label: "Spotřeba od výroby", min: 0, max: 10000000, step: 0.01, def: 1, def2: 10 }, freq: { unit: "Hz", label: "Frekvence", min: 45, max: 65, step: 0.1, def: 49.8, def2: 50.2 }, pf: { unit: "", label: "Účiník", min: 0, max: 1, step: 0.01, def: 0.8, def2: 0.95 } } },
  pms5003: { untested: true, name: "Prach PMS5003 / PMS7003", what: "Jemný prach ve vzduchu (PM2,5, PM1, PM10) — smog, kouř z krbu, dílna.", bus: "uart",
    wires: [{ label: "VCC", to: "5V", color: "#e5484d", note: "potřebuje 5 V (~100 mA) kvůli větráčku" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "TX", to: "pin", color: "#30c48d", note: "do RX desky (3,3 V)" }, { label: "RX", to: "pin2", color: "#f5c542", note: "z TX desky" }],
    notes: ["Hodnoty v µg/m³. Do 25 dobré, nad 50 špatné ovzduší (PM2,5).", "Větráček se opotřebí — kdo chce delší život, zapíná ho jen občas."],
    metrics: { value: { unit: "µg/m³", label: "PM2,5", min: 0, max: 1000, step: 1, def: 25, def2: 50 }, pm1: { unit: "µg/m³", label: "PM1", min: 0, max: 1000, step: 1, def: 20, def2: 40 }, pm10: { unit: "µg/m³", label: "PM10", min: 0, max: 1000, step: 1, def: 40, def2: 80 } } },
  ld2410: { untested: true, name: "Radar LD2410 (vzdálenost)", what: "Pozná člověka i v klidu a řekne, jak daleko je (cm).", bus: "uart",
    wires: [{ label: "VCC", to: "5V", color: "#e5484d" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "TX", to: "pin", color: "#30c48d", note: "do RX desky" }, { label: "RX", to: "pin2", color: "#f5c542", note: "z TX desky" }],
    notes: ["Jen pro přítomnost ano/ne stačí výstup OUT → „Přítomnost (radar)“. Tahle karta čte i vzdálenost přes sériovou linku (256000 Bd).", "Citlivost se nastavuje mobilní aplikací HLKRadarTool přes Bluetooth."],
    metrics: { value: { unit: "cm", label: "Vzdálenost člověka", min: 0, max: 800, step: 1, def: 100, def2: 300 }, pres: { unit: "", label: "Přítomnost (1 = někdo je)", min: 0, max: 1, step: 1, def: 1, def2: 1 }, move: { unit: "", label: "Pohyb (1 = hýbe se)", min: 0, max: 1, step: 1, def: 1, def2: 1 } } },
  max31855: { untested: true, name: "Termočlánek K (MAX31855)", what: "Vysoké teploty až do ~1300 °C — pec, udírna, gril, výfuk.", bus: "spi",
    wires: [{ label: "VIN", to: "3V3", color: "#e5484d" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "DO (SO)", to: "pin", color: "#30c48d" }, { label: "CLK", to: "pin2", color: "#f5c542" }, { label: "CS", to: "pin3", color: "#FFB547" }],
    notes: ["Termočlánek má polaritu — když teplota při ohřevu klesá, prohoď žlutý a červený drát.", "MAX6675 je starší a už se nevyrábí — kupuj MAX31855."],
    metrics: { temp: { ...M_TEMP, min: -200, max: 1350, def: 200, def2: 250 } } },
  max31865: { untested: true, name: "PT100 / PT1000 (MAX31865)", what: "Velmi přesný odporový teploměr −200…+600 °C — bojler, kotel, varna, laboratoř.", bus: "spi",
    wires: [{ label: "VIN", to: "3V3", color: "#e5484d" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "SDO", to: "pin", color: "#30c48d" }, { label: "CLK", to: "pin2", color: "#f5c542" }, { label: "CS", to: "pin3", color: "#FFB547" }, { label: "SDI", to: "pin4", color: "#FF8A7A" }],
    notes: ["Na modulu je třeba propájet propojky podle 2/3/4 vodičů (návod Adafruit).", "Referenční odpor: modul pro PT100 má 430 Ω, pro PT1000 4300 Ω."],
    metrics: { temp: { ...M_TEMP, min: -200, max: 600, def: 60, def2: 80 } } },
  ina226: { untested: true, name: "INA226 (proud a napětí)", what: "Přesnější měřič napětí a proudu — solár, baterie 24 V.", bus: "i2c", addrs: [0x40, 0x41, 0x44, 0x45], wires: W.i2c, notes: ["Měřený obvod vedeš přes svorky VIN+ a VIN−.", "Měří do 36 V. Počítá s bočníkem 0,1 Ω (R100 na modulu) — s R010 nastav korekci proudu 10."], metrics: { volt: { unit: "V", label: "Napětí", min: 0, max: 36, step: 0.01, def: 11.5, def2: 12.5 }, curr: { unit: "mA", label: "Proud", min: -800, max: 800, step: 1, def: 100, def2: 500 }, power: { unit: "mW", label: "Výkon", min: 0, max: 28800, step: 1, def: 1000, def2: 5000 } } },
  ina219: { name: "INA219 (proud a napětí)", what: "Měří napětí, proud a spotřebu — baterie, solár, čerpadlo.", bus: "i2c", addrs: [0x40, 0x41, 0x44, 0x45], wires: W.i2c, notes: ["Měřený obvod vedeš přes svorky VIN+ a VIN−.", "Měří do 26 V a ±3,2 A (bočník 0,1 Ω)."], metrics: { volt: { unit: "V", label: "Napětí", min: 0, max: 26, step: 0.01, def: 11.5, def2: 12.5 }, curr: { unit: "mA", label: "Proud", min: -3200, max: 3200, step: 1, def: 100, def2: 1000 }, power: { unit: "mW", label: "Výkon", min: 0, max: 83200, step: 1, def: 1000, def2: 5000 } } },
  ph: { name: "pH sonda (PH-4502C)", what: "Kyselost vody — akvárium, bazén, hydroponie.", bus: "analog", wires: [{ label: "V+", to: "5V", color: "#e5484d" }, { label: "G", to: "GND", color: "#3b3f46" }, { label: "Po", to: "pin", color: "#b57bff", note: "max 3,3 V — trimrem nastav Po" }], metrics: { value: { unit: "pH", label: "pH", min: 0, max: 14, step: 0.01, def: 7, def2: 7.5 } } },
  tds: { name: "TDS (vodivost vody)", what: "Kolik je ve vodě rozpuštěných látek — čistota vody.", bus: "analog", wires: W.analog, metrics: { value: { unit: "ppm", label: "TDS", min: 0, max: 1000, step: 1, def: 400, def2: 700 } } },
  ntc: { name: "NTC teploměr", what: "Jednoduchý teploměr (termistor) na analogovém pinu.", bus: "analog", wires: W.analog, metrics: { temp: { ...M_TEMP, min: -20, max: 80 } } },
  soil: { name: "Vlhkost půdy (kapacitní)", what: "Zapíchneš do květináče a víš, kdy zalít.", bus: "analog", wires: W.analog, notes: ["Kupuj „capacitive soil moisture v1.2“ — nekoroduje.", "Kalibrace: změř napětí na suchu a ve sklenici vody."], metrics: { value: { unit: "%", label: "Vlhkost půdy", min: 0, max: 100, step: 1, def: 30, def2: 60 } } },
  mq: { name: "Plyn / kouř (MQ-2, MQ-135)", what: "Ucítí kouř, plyn nebo zkažený vzduch. Ukazuje relativní míru.", bus: "analog", wires: [{ label: "VCC", to: "5V", color: "#e5484d" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "AO", to: "pin", color: "#b57bff", note: "přes dělič 10k/20k" }], notes: ["Po zapnutí se 1–2 minuty nahřívá, hodnoty jsou zprvu vyšší.", "Není to certifikovaný detektor — chraň život skutečným hlásičem."], metrics: { value: { unit: "%", label: "Znečištění", min: 0, max: 100, step: 1, def: 30, def2: 60 } } },
  sound: { untested: true, name: "Hlasitost (KY-037 / KY-038)", what: "Jak hlasitě je kolem — hluk, pláč, štěkot, běžící stroj.", bus: "analog",
    wires: [{ label: "+", to: "3V3", color: "#e5484d" }, { label: "G", to: "GND", color: "#3b3f46" }, { label: "AO", to: "pin", color: "#b57bff" }, { label: "DO", to: "", color: "#888", note: "nezapojovat" }],
    notes: ["Napájej z 3V3 — z 5 V by výstup AO přetekl rozsah pinu.", "Modrým trimrem natoč klid kolem poloviny (zhasne LED L2), pak je nejcitlivější.", "Ukazuje relativní hlasitost 0–100 %, ne decibely."],
    metrics: { value: { unit: "%", label: "Hlasitost", min: 0, max: 100, step: 1, def: 30, def2: 60 } } },
  pulse: { untested: true, name: "Tep (KY-039)", what: "Tep srdce z prstu — pro hraní a pokusy, ne jako zdravotní přístroj.", bus: "analog",
    wires: [{ label: "+", to: "3V3", color: "#e5484d" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "S", to: "pin", color: "#b57bff" }],
    notes: ["Prst polož lehce mezi LED a fototranzistor a nehýbej s ním. Ve tmě (zakrytý) měří líp.", "První hodnota asi po 5 s. Jen jedno čidlo tepu na desku.", "Není to zdravotnický přístroj."],
    metrics: { value: { unit: "bpm", label: "Tep", min: 30, max: 200, step: 1, def: 60, def2: 100 } } },
  joystick: { untested: true, name: "Joystick (KY-023)", what: "Páčka do dvou směrů — každá osa je jedna karta −100…100 %.", bus: "analog",
    wires: [{ label: "+5V", to: "3V3", color: "#e5484d", note: "dej na 3V3, ne 5 V" }, { label: "GND", to: "GND", color: "#3b3f46" }, { label: "VRx / VRy", to: "pin", color: "#b57bff", note: "jedna osa na kartu" }, { label: "SW", to: "", color: "#888", note: "karta Tlačítko" }],
    notes: ["Osa X a osa Y jsou dvě karty, každá na svém analogovém pinu.", "Stisk páčky (SW) přidej jako kartu Tlačítko — SW spíná na GND.", "V klidu ukazuje 0 (malé chvění se ignoruje)."],
    metrics: { value: { unit: "%", label: "Výchylka", min: -100, max: 100, step: 1, def: 50, def2: -50 } } },
  ir: { untested: true, name: "IR přijímač (KY-022)", what: "Přijme tlačítko z obyčejného dálkového ovládání (protokol NEC — většina levných ovladačů).", bus: "digital",
    wires: [{ label: "+", to: "3V3", color: "#e5484d" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "S", to: "pin", color: "#30c48d" }],
    notes: ["Karta ukazuje kód tlačítka, dokud ho držíš; jinak −1.", "Kód zjistíš tak, že stiskneš tlačítko a opíšeš ho z nastavení karty. Pak dej automatizaci „když IR = kód“.", "Ovladače od televizí často používají jiný protokol (RC5, Sony) — ty karta nepozná."],
    metrics: { value: { unit: "", label: "Kód tlačítka", min: -1, max: 255, step: 1, def: 12, def2: 24 } } },
  hx711: { name: "Váha (HX711 + tenzometr)", what: "Zváží krmivo, pelety, kanystr, včelí úl…", bus: "dual", wires: W.hx711, notes: ["Tenzometr (4 drátky) jde do svorek E+, E−, A+, A− na modulu HX711.", "Po zapojení stiskni „Vynulovat (tára)“ s prázdnou váhou, pak polož známé závaží a nastav násobič."], metrics: { value: { unit: "g", label: "Hmotnost", min: -100000, max: 200000, step: 1, def: 500, def2: 1000 } } },
  hcsr04: { name: "Ultrazvukový dálkoměr (HC-SR04 / SRF05)", what: "Levně změří vzdálenost — např. hladinu v nádrži.", bus: "dual", wires: W.hcsr04, notes: ["SRF05 má 5 pinů: VCC, Trig, Echo, MODE (OUT) a GND. Pin MODE (OUT) nech nezapojený — pak pracuje stejně jako HC-SR04."], metrics: { value: { unit: "cm", label: "Vzdálenost", min: 2, max: 400, step: 0.1, def: 30, def2: 100 } } },
  encoder: { name: "Otočný knoflík (KY-040)", what: "Točením nastavíš číslo — jas lampy, cílovou teplotu, rychlost motoru. Stiskem zapneš / vypneš.", bus: "dual", wires: W.encoder, notes: ["Modul KY-040 má vlastní pull-up odpory, holý enkodér zapoj mezi piny a GND (deska si zapne vnitřní pull-up).", "Točí se obráceně? Prohoď CLK a DT, nebo zaškrtni „Obrátit směr“."], metrics: { value: { unit: "", label: "Hodnota", min: -100000, max: 100000, step: 1, def: 50, def2: 80 } } },
  counter: { name: "Čítač pulzů", what: "Počítá impulzy — elektroměr (S0), vodoměr, anemometr, srážkoměr, otáčky.", bus: "pulse", wires: W.counter, notes: ["Elektroměr S0: S0+ na pin, S0− na GND. Vodoměr s jazýčkem: kontakt mezi pin a GND.", "Počet „celkem“ se počítá od zapnutí desky."], metrics: { min: { unit: "/min", label: "Za minutu", min: 0, max: 100000, step: 0.01, def: 1, def2: 10 }, hour: { unit: "/h", label: "Za hodinu", min: 0, max: 1000000, step: 0.01, def: 1, def2: 3 }, total: { unit: "", label: "Celkem", min: 0, max: 10000000, step: 0.01, def: 10, def2: 100 } } },
  ble: { name: "Bluetooth teploměr (BLE)", what: "Bezdrátový teploměr a vlhkoměr na baterku — žádné dráty, deska jen poslouchá, co vysílá.", bus: "ble", wires: [],
    notes: ["Umí: Xiaomi LYWSD03MMC / MHO-C401 / CGG1 s firmwarem pvvx nebo ATC, BTHome (Shelly BLU H&T…), starší Xiaomi LYWSDCGQ a Govee H5072/H5075/H5074.",
      "Xiaomi LYWSD03MMC s původním firmwarem vysílá šifrovaně — nahraj mu zdarma firmware pvvx (stránka „Telink Flasher“ v prohlížeči na mobilu).",
      "Dosah je kolem 10 m přes zeď. ESP32-S2 Bluetooth nemá."],
    metrics: { temp: M_TEMP, hum: M_HUM, batt: { unit: "%", label: "Baterie", min: 0, max: 100, step: 1, def: 20, def2: 50 } } },
  espnow: { name: "Čidlo z jiné desky (ESP-NOW)", what: "Hodnota z jiné desky Plugo v dosahu — bez routeru, bez drátů. Třeba teplota ze skleníku na desku v domě.", bus: "espnow", wires: [],
    notes: ["Na druhé desce zapni v Systému „Posílat hodnoty jiným deskám“.",
      "Dosah je jako u Wi‑Fi (desítky metrů, venku i přes 100 m). Obě desky musí být na stejném Wi‑Fi kanálu: ve stejné domácí Wi‑Fi to platí samo, deska bez domácí Wi‑Fi vysílá na kanálu 6.",
      "Desky se stejnou „skupinou“ se slyší; jiná skupina = ignorují se."],
    metrics: { temp: M_TEMP, hum: { ...M_HUM, label: "Procenta (vlhkost, půda…)" }, value: { unit: "", label: "Hodnota", min: -100000, max: 100000, step: 0.01, def: 1, def2: 10 } } },
  flow: { name: "Průtokoměr vody (YF-S201)", what: "Kolik vody teče (litry za minutu) a kolik už proteklo.", bus: "pulse", wires: W.flow, notes: ["YF-S201 dává asi 450 pulzů na litr (nastav v „Pulzů na litr“)."], metrics: { value: { unit: "l/min", label: "Průtok", min: 0, max: 60, step: 0.1, def: 1, def2: 5 } } }
};

/** Binární „ano/ne“ čidla — všechna jsou kind binary_sensor, liší se jen textem a zapojením. */
export const BINARY_KINDS = {
  generic: { name: "Obecný vstup", what: "Cokoli, co je buď zapnuté, nebo vypnuté.", wires: W.digital, on: "Zapnuto", off: "Vypnuto" },
  pir: { name: "Pohybové čidlo (PIR)", what: "Pozná, že se v místnosti někdo pohnul.", wires: W.digital5, on: "Pohyb!", off: "Klid", notes: ["Na modulu HC-SR501 jsou dva trimry: citlivost a jak dlouho drží signál.", "Po zapnutí se asi minutu „učí“ — zprvu může hlásit pohyb."] },
  radar: { name: "Přítomnost (radar LD2410)", what: "Pozná i člověka, který sedí v klidu — lepší než PIR.", wires: W.digital5, on: "Někdo je tu", off: "Nikdo" },
  leak: { name: "Únik vody (zaplavení)", what: "Zahlásí, že na podlaze je voda — pračka, bojler, sklep.", wires: W.digital, on: "VODA!", off: "Sucho", invert: true, notes: ["Destičku polož na zem tam, kde by voda tekla jako první."] },
  door: { name: "Dveře / okno (jazýčkový kontakt)", what: "Magnetický kontakt — pozná, že jsou dveře nebo okno otevřené.", wires: W.button, on: "Otevřeno", off: "Zavřeno", notes: ["Jednu část nalep na rám, magnet na křídlo. Když se oddálí, kontakt se rozpojí."] },
  button: { name: "Tlačítko", what: "Obyčejné tlačítko — třeba „zapni světlo“.", wires: W.button, on: "Stisknuto", off: "Puštěno", invert: true },
  float: { name: "Plovák (hladina)", what: "Plovákový spínač — hlídá, jestli je v nádrži dost vody.", wires: W.button, on: "Plno", off: "Málo vody", invert: true },
  optical: { untested: true, name: "Optická hladina (IR hrot)", what: "Skleněný hrot pozná vodu přesně na milimetr — doplňování odpařené vody v akváriu.", wires: W.digital5, on: "Voda je", off: "Bez vody",
    notes: ["Napájení 5 V; výstup musí být 3,3 V (nebo přes dělič). Hrot drž čistý — usazeniny ho matou."] },
  contactless: { untested: true, name: "Bezkontaktní hladina (XKC-Y25)", what: "Nalepí se zvenku na nádobu — pozná vodu přes stěnu z plastu nebo skla, nic nesahá do vody.", wires: W.digital5, on: "Voda je", off: "Bez vody",
    notes: ["Napájení 5–12 V, výstup přes dělič nebo verze s výstupem 3,3 V (XKC-Y25-NPN/PNP — zvol tu, co dává 3,3 V).", "Stěna nádoby max. ~20 mm, bez kovu. Lep čidlo do výšky hladiny, kterou chceš hlídat."] },
  vibration: { name: "Otřesy (SW-420)", what: "Pozná otřes nebo vibrace — pračka dopere, někdo bouchá.", wires: W.digital, on: "Otřes", off: "Klid" },
  clap: { name: "Zvuk – tlesknutí (KY-037 / KY-038)", what: "Pozná hlasitý zvuk nad nastavenou mez — tlesknutí, bouchnutí dveří.",
    wires: [{ label: "+", to: "3V3", color: "#e5484d" }, { label: "G", to: "GND", color: "#3b3f46" }, { label: "DO", to: "pin", color: "#30c48d" }],
    notes: ["Mez nastavíš modrým trimrem: točíš, dokud LED L2 v tichu nezhasne.", "Hlasitost v % ukáže karta „Hlasitost“ (výstup AO)."], on: "Zvuk", off: "Ticho" }
};

/** Čítač pulzů jako srážkoměr nebo anemometr — jen jiné jednotky (firmware počítá stejně). */
export const COUNTER_MODES = {
  rain: { name: "Srážkoměr", scale: 3.03, metric: "total", metrics: {
    total: { unit: "mm", label: "Srážky od zapnutí", min: 0, max: 10000, step: 0.1, def: 1, def2: 10 },
    hour: { unit: "mm/h", label: "Intenzita deště", min: 0, max: 200, step: 0.1, def: 1, def2: 10 },
    min: { unit: "mm/min", label: "Srážky za minutu", min: 0, max: 10, step: 0.01, def: 0.1, def2: 1 } } },
  wind: { name: "Anemometr", scale: 3.03, metric: "min", metrics: {
    min: { unit: "m/s", label: "Rychlost větru", min: 0, max: 60, step: 0.1, def: 5, def2: 12 },
    hour: { unit: "m/s", label: "Rychlost větru", min: 0, max: 60, step: 0.1, def: 5, def2: 12 },
    total: { unit: "m", label: "Uběhnutý vítr", min: 0, max: 10000000, step: 1, def: 1000, def2: 10000 } } }
};

/** Kde vzít specifikaci čidla pro blok (nebo null). */
export function sensorSpec(block) {
  if (!block) return null;
  if (block.kind === "temperature" && block.source === "ds18b20") return SENSOR_SPECS.ds18b20;
  if (block.kind === "sensor") return SENSOR_SPECS[block.source] || null;
  return null;
}

/** Metrika bloku podle specifikace — vrací {unit,label,min,max,...} nebo null. */
export function specMetric(block) {
  const spec = sensorSpec(block);
  if (!spec) return null;
  const m = block.metric || "value";
  if (block.source === "counter" && COUNTER_MODES[block.mode]) {
    const cm = COUNTER_MODES[block.mode].metrics;
    if (cm[m]) return cm[m];
  }
  return spec.metrics[m] || spec.metrics.value || spec.metrics[Object.keys(spec.metrics)[0]] || null;
}

/** Zdroje, které jsou nové ve v3 — staré mají vlastní větve ve watchProfile. */
export const V3_SOURCES = new Set(["bme280", "scd40", "ina219", "soil", "mq", "hx711", "hcsr04", "flow", "encoder", "counter", "ble", "espnow", "sht4x", "orp", "ec", "level", "do", "winddir", "ltr390", "ina226", "pzem", "pms5003", "ld2410", "max31855", "max31865",
  "sound", "pulse", "joystick", "ir"]);
/** Čidla ze sady KY (zvuk, tep, joystick, IR přijímač) — jeden vlastní pin. */
export const KY_SOURCES = new Set(["sound", "pulse", "joystick", "ir"]);
/** Čidla na sériové lince (pin = RX, pin2 = TX) a na programovém SPI (pin = SO, pin2 = SCK, pin3 = CS, pin4 = SDI). */
export const UART_SPI = new Set(["pzem", "pms5003", "ld2410", "max31855", "max31865"]);
export const UART_ONLY = new Set(["pzem", "pms5003", "ld2410"]);

/** Vzdálená karta ESP-NOW: „AA:BB:CC:DD:EE:FF/idKarty“. */
export const REMOTE_RE = /^([0-9A-F]{2}:){5}[0-9A-F]{2}\/[^\s\/]{1,16}$/;

/** BLE adresa ve tvaru „A4:C1:38:12:34:56“ (velká písmena). Prázdná = zatím nevybraný teploměr. */
export function normBleAddr(v) {
  const hex = String(v || "").toUpperCase().replace(/[^0-9A-F]/g, "");
  if (hex.length !== 12) return null;
  return hex.match(/../g).join(":");
}
/** Čip má Bluetooth (ESP32-S2 ne). */
export function boardCanBle(boardId) { return boardId !== "esp32s2" && !(BOARDS[boardId] && BOARDS[boardId].bleOff); }
/** ESP32-C3 (4 MB flash): firmware s Bluetooth (jádro 3.x) se vejde jen do varianty „s Bluetooth“
 *  (jeden velký program, bez aktualizací přes Wi‑Fi, menší úložiště). */
export function bleNeedsVariant(boardId) { return !!(BOARDS[boardId] && BOARDS[boardId].bleEnv); }
/** Firmware na desce bude umět Bluetooth: S3 vždy, C3 jen se storage „ble“, S2 a klasické ESP32 ne. */
export function boardHasBle(boardId, storage) {
  if (!boardCanBle(boardId)) return false;
  return !bleNeedsVariant(boardId) || storage === "ble";
}

/** Seznam metrik čidla pro výběr v nastavení: [{id,label,unit}]. */
export function metricChoices(block) {
  const spec = sensorSpec(block);
  if (!spec) return [];
  return Object.entries(spec.metrics).map(([id, m]) => ({ id, label: m.label, unit: m.unit }));
}

/* ---------- Zapojení (obrázek drátků) ---------- */

/** Vrátí drátky pro blok: [{label, to, toText, color, note}] + poznámky. */
export function wiringFor(block) {
  if (!block) return null;
  let wires = null;
  let notes = [];
  let title = "";
  const spec = sensorSpec(block);
  if (spec) {
    wires = spec.wires;
    notes = spec.notes || [];
    title = spec.name;
  } else if (block.kind === "binary_sensor") {
    const bk = BINARY_KINDS[block.source] || BINARY_KINDS.generic;
    wires = bk.wires;
    notes = bk.notes || [];
    title = bk.name;
  } else if (block.kind === "digital_out" && block.source === "ir") {
    wires = [{ label: "S", to: "pin", color: "#30c48d" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "střední", to: "", color: "#888", note: "nezapojovat" }];
    title = "IR vysílač (KY-005)";
    notes = ["Dosah z pinu asi 1–3 m. LED miř na přijímač spotřebiče.", "Na delší dosah: LED přes tranzistor (2N2222) a odpor 33–47 Ω z 5 V."];
  } else if (block.kind === "digital_out" && block.source === "ky019") {
    wires = [{ label: "+", to: "5V", color: "#e5484d", note: "jen tento modul s cívkou 05VDC" }, { label: "−", to: "GND", color: "#3b3f46" }, { label: "S", to: "pin", color: "#30c48d" }];
    title = "Relé KY-019 (cívka 5 V)";
    notes = ["Na relé musí být nápis SRD-05VDC. Relé s cívkou 03VDC nikdy nedávej na 5 V — shoří.", "Signál 3,3 V z pinu modul sepne přes svůj tranzistor. Když necvakne, chybí 5 V nebo společná zem.", "Na druhou stranu (COM a NO) zapojíš spotřebič. 230 V jen pokud víš, co děláš!"];
  } else if (block.kind === "digital_out" || block.kind === "digital_schedule" || block.kind === "thermostat") {
    wires = W.relay;
    title = "Relé modul";
    notes = ["VCC podle cívky relé (nápis na relé): 03VDC → 3V3, 05VDC → 5V. Cívku 3 V nikdy nedávej na 5 V.", "Na druhou stranu relé (svorky COM a NO) zapojíš spotřebič. 230 V jen pokud víš, co děláš!", "Když relé spíná obráceně, zaškrtni „Obrácená logika“."];
  } else if (block.kind === "pwm_curve" || block.kind === "pwm_map") {
    wires = W.mosfet;
    title = "LED pásek přes MOSFET modul";
    notes = ["Deska neutáhne LED přímo — dej mezi ně MOSFET modul (např. IRF520 / „PWM driver“).", "Napájení pásku (12/24 V) jde do MOSFET modulu, ne do desky. GND propoj."];
  } else if (block.kind === "display" && (block.source === "ssd1306" || block.source === "lcd1602" || block.source === "lcd2004")) {
    wires = W.i2c;
    title = block.source === "ssd1306" ? "OLED displej" : "LCD displej";
    if (block.source !== "ssd1306") wires = [{ label: "VCC", to: "5V", color: "#e5484d" }, ...W.i2c.slice(1)];
  } else if (block.kind === "i2c_expander" || block.kind === "ads1115") {
    wires = W.i2c;
    title = block.kind === "ads1115" ? "ADS1115" : "Expandér";
  } else if (block.kind === "stepper") {
    wires = W.stepper.slice();
    if (Number(block.pin3) >= 0) wires.push({ label: "EN (zapnout)", to: "pin3", color: "#FFB547" });
    if (Number(block.pin4) >= 0) wires.push({ label: "Koncák nuly", to: "pin4", color: "#FF8A7A" });
    title = "Driver krokového motoru (A4988, DRV8825, TMC2208)";
    notes = ["Motor (4 dráty, dvě cívky) jde do 1A 1B 2A 2B driveru. Cívku najdeš multimetrem — dva dráty s malým odporem patří k sobě.", "Driver potřebuje napájení motoru 8–35 V (VMOT + GND) a logiku 3,3 V z desky (VDD). Bez kondenzátoru 100 µF u VMOT se driver může zničit.", "Na driveru nastav trimrem proud podle motoru — jinak se motor přehřívá nebo ztrácí kroky.", "Koncák nuly: mikrospínač mezi pin a GND (deska si zapne vnitřní pull-up)."];
  } else if (block.kind === "motor") {
    wires = block.mode === "pwmdir" ? W.motorDir : W.motor;
    title = block.mode === "pwmdir" ? "Driver s PWM a DIR (Cytron, BTS7960…)" : "H-můstek (L298N, DRV8833, L9110)";
    notes = ["Motor napájej z vlastního zdroje (baterie, adaptér) do svorky driveru — nikdy ne z desky. GND zdroje, driveru a desky musí být spojené.", "Motor se dvěma dráty jde do svorek OUT1 a OUT2 driveru. Točí se obráceně? Zaškrtni v nastavení „Obrátit směr“.", "L298N: nech nasazený jumper ENA (plná rychlost) — rychlost řídí deska přes IN1/IN2. Na L298N dej frekvenci 1000 Hz, DRV8833 zvládne 20 000 Hz (motor nepíská)."];
  } else if (block.kind === "buzzer") {
    wires = W.buzzer;
    title = block.passive ? "Pasivní bzučák (modul)" : "Aktivní bzučák (modul)";
    notes = block.passive
      ? ["Pasivní bzučák neumí pípat sám — deska mu posílá tón. Proto umí různé výšky a ding-dong.", "Holý bzučák bez modulu: + na pin přes odpor 100 Ω, − na GND."]
      : ["Aktivní bzučák pípá sám, jakmile dostane proud (poznáš ho podle nálepky nahoře). Tón má jen jeden.", "Holý bzučák bez modulu: + na pin, − na GND (malé 3V bzučáky to zvládnou přímo)."];
  } else if (block.kind === "cover") {
    wires = W.cover;
    title = "Dvojité relé";
    notes = ["Motor rolety má tři dráty: společný (modrý, N), NAHORU a DOLŮ (černý a hnědý). Společný jde na motor rovnou, NAHORU na NO kontakt relé IN1, DOLŮ na NO kontakt relé IN2. COM obou relé na fázi.", "230 V zapojuje elektrikář! Deska sama hlídá, aby obě relé nikdy nesepnula současně.", "Trubkový motor rolety musí mít vlastní koncové spínače (běžné motory je mají) — deska na krajích jen chvilku dojíždí."];
  } else if (block.kind === "servo") {
    wires = W.servo;
    title = "Servo";
    notes = ["Servo ber proud ze samostatného zdroje 5 V (pro malé SG90 stačí 1 A, pro velká MG996R 2–3 A). Z pinu 5V desky by se deska při rozjezdu restartovala.", "Minus zdroje propoj s GND desky — bez společné země servo nereaguje.", "Když servo na krajích drnčí, zmenši mezní úhly v nastavení."];
  } else if (block.kind === "doser") {
    wires = W.mosfet;
    title = "Peristaltické čerpadlo přes MOSFET";
  }
  if (!wires) return null;
  const pin = Number(block.pin);
  const pin2 = Number(block.pin2);
  const out = wires.map((w) => {
    let toText = w.to;
    if (w.to === "pin") toText = pin >= 0 ? "GPIO " + pin : "pin";
    else if (w.to === "pin2") toText = pin2 >= 0 ? "GPIO " + pin2 : "druhý pin";
    else if (w.to === "pin3" || w.to === "pin4") toText = Number(block[w.to]) >= 0 ? "GPIO " + Number(block[w.to]) : "nepoužito";
    else if (!w.to) toText = "nezapojeno";
    return { ...w, toText };
  });
  return { title, wires: out, notes };
}

/* ---------- Automatické hledání čidel na I²C ---------- */

/** Co může být na dané I2C adrese — pro „Našel jsem…“. */
export const I2C_KNOWN = {
  0x10: [{ preset: "veml7700", name: "VEML7700 — luxmetr" }],
  0x23: [{ preset: "bh1750", name: "BH1750 — luxmetr" }],
  0x5c: [{ preset: "bh1750", name: "BH1750 — luxmetr" }],
  0x29: [{ preset: "vl53l0x", name: "VL53L0X/L1X — laserový dálkoměr" }],
  0x38: [{ preset: "aht10", name: "AHT10/AHT20 — teplota a vlhkost" }],
  0x39: [{ preset: "as7341", name: "AS7341 — spektrum (PAR)" }],
  0x3c: [{ preset: "oled", name: "OLED displej 128×64" }],
  0x3d: [{ preset: "oled", name: "OLED displej 128×64" }],
  0x40: [{ preset: "htu21", name: "HTU21D — teplota a vlhkost" }, { preset: "ina219-curr", name: "INA219 — proud a napětí" }],
  0x41: [{ preset: "ina219-curr", name: "INA219 — proud a napětí" }],
  0x44: [{ preset: "sht31-temp", name: "SHT31 — teplota a vlhkost" }, { preset: "ina219-curr", name: "INA219 — proud a napětí" }],
  0x45: [{ preset: "sht31-temp", name: "SHT31 — teplota a vlhkost" }, { preset: "ina219-curr", name: "INA219 — proud a napětí" }],
  0x48: [{ preset: "ads1115", name: "ADS1115 — převodník analogu" }],
  0x62: [{ preset: "scd40-co2", name: "SCD40 — CO₂ ve vzduchu" }],
  0x68: [{ preset: "ds3231", name: "DS3231 — přesné hodiny" }],
  0x76: [{ preset: "bme280-temp", name: "BME280 — teplota, vlhkost, tlak" }],
  0x77: [{ preset: "bme280-temp", name: "BME280 — teplota, vlhkost, tlak" }]
};
// PCF8574 se přidá k tomu, co už na adrese je (0x23 je i BH1750 — dřív ho přepsal)
for (let a = 0x20; a <= 0x27; a++) I2C_KNOWN[a] = (I2C_KNOWN[a] || []).concat([{ preset: "pcf8574", name: "PCF8574 — expandér / LCD převodník" }]);

/** Ze seznamu nalezených adres udělá návrhy, vynechá co už v návrhu je. */
export function i2cSuggestions(addrs, config) {
  const have = new Set((config && config.blocks || []).map((b) => b.source).filter(Boolean));
  const out = [];
  for (const raw of addrs || []) {
    const a = Number(raw);
    const hits = I2C_KNOWN[a];
    const hex = "0x" + a.toString(16).padStart(2, "0");
    if (!hits) {
      out.push({ addr: a, hex, preset: null, name: "Neznámé zařízení", known: false });
      continue;
    }
    const rows = hits.map((h) => {
      // „už máš“ podle zdroje v předvolbě (OLED má source „ssd1306“, ne „oled“)
      const p = PRESETS.find((x) => x.id === h.preset);
      const src = p && p.block && p.block.source ? p.block.source : h.preset.split("-")[0];
      return { addr: a, hex, preset: h.preset, name: h.name, known: true, already: have.has(src) || have.has(h.preset) };
    });
    // Jedna adresa = jedno zařízení: když už jednu z možností máš, je to ona — ostatní nenabízet.
    const mine = rows.filter((r) => r.already);
    if (mine.length) { out.push(mine[0]); continue; }
    // Víc možností na jedné adrese → deska nepozná, které to je; řekni to.
    if (rows.length > 1) rows.forEach((r) => { r.maybe = true; });
    out.push(...rows);
  }
  return out;
}

/* ---------- Je to normální? (verdikt pro laika) ---------- */

/** Pásma pro verdikt: seřazená podle hodnoty, každé {upTo, level, text}. level: ok | warn | bad | info */
const COMFORT = {
  "temp:room": [
    { upTo: 16, level: "bad", text: "Zima" }, { upTo: 19, level: "warn", text: "Chladno" },
    { upTo: 25, level: "ok", text: "Příjemně" }, { upTo: 28, level: "warn", text: "Teplo" },
    { upTo: Infinity, level: "bad", text: "Horko" }
  ],
  "temp:aquarium": [
    { upTo: 22, level: "bad", text: "Pro rybky zima" }, { upTo: 24, level: "warn", text: "Na spodní hraně" },
    { upTo: 28, level: "ok", text: "Pro rybky ideál" }, { upTo: 30, level: "warn", text: "Teplá voda" },
    { upTo: Infinity, level: "bad", text: "Pro rybky horko!" }
  ],
  "hum:room": [
    { upTo: 30, level: "bad", text: "Velmi suchý vzduch" }, { upTo: 40, level: "warn", text: "Sušší vzduch" },
    { upTo: 60, level: "ok", text: "Vlhkost v pořádku" }, { upTo: 70, level: "warn", text: "Vlhčí — větrej" },
    { upTo: Infinity, level: "bad", text: "Riziko plísně" }
  ],
  "co2": [
    { upTo: 800, level: "ok", text: "Čerstvý vzduch" }, { upTo: 1200, level: "warn", text: "Bylo by dobré vyvětrat" },
    { upTo: 2000, level: "bad", text: "Vyvětrej!" }, { upTo: Infinity, level: "bad", text: "Špatný vzduch — hned větrat" }
  ],
  "soil": [
    { upTo: 25, level: "bad", text: "Sucho — zalij" }, { upTo: 40, level: "warn", text: "Brzy zalít" },
    { upTo: 80, level: "ok", text: "Zalito" }, { upTo: Infinity, level: "warn", text: "Hodně mokro" }
  ],
  "ph:aquarium": [
    { upTo: 6, level: "bad", text: "Moc kyselé" }, { upTo: 6.5, level: "warn", text: "Kyselejší" },
    { upTo: 7.8, level: "ok", text: "pH v pořádku" }, { upTo: 8.3, level: "warn", text: "Zásaditější" },
    { upTo: Infinity, level: "bad", text: "Moc zásadité" }
  ],
  "mq": [
    { upTo: 25, level: "ok", text: "Vzduch čistý" }, { upTo: 50, level: "warn", text: "Něco je ve vzduchu" },
    { upTo: Infinity, level: "bad", text: "Plyn nebo kouř!" }
  ],
  "lux": [
    { upTo: 10, level: "info", text: "Tma" }, { upTo: 200, level: "info", text: "Šero" },
    { upTo: 1000, level: "info", text: "Světlo jako v místnosti" }, { upTo: 10000, level: "info", text: "Venku zataženo" },
    { upTo: Infinity, level: "info", text: "Slunce" }
  ],
  "press": [
    { upTo: 1000, level: "info", text: "Nízký tlak — spíš déšť" }, { upTo: 1020, level: "info", text: "Normální tlak" },
    { upTo: Infinity, level: "info", text: "Vysoký tlak — spíš jasno" }
  ]
};

/** Prostředí čidla: block.place = "room" | "aquarium" | "outdoor" | "" (auto). */
export const PLACES = [
  { id: "", name: "Neřeším" },
  { id: "room", name: "Místnost" },
  { id: "aquarium", name: "Akvárium / voda" },
  { id: "outdoor", name: "Venku" },
  { id: "plant", name: "Květina / skleník" }
];

/** Verdikt pro hodnotu: {level, text} nebo null, když se hodnotit nedá. */
export function verdictFor(block, value) {
  if (!block || value == null || !Number.isFinite(Number(value))) return null;
  const v = Number(value);
  const src = block.source;
  const place = block.place || "";
  let key = null;
  if (block.kind === "sensor" || block.kind === "temperature") {
    const metric = block.kind === "temperature" ? "temp" : (block.metric || "value");
    if (src === "scd40" && metric === "value") key = "co2";
    else if (src === "soil") key = "soil";
    else if (src === "mq") key = "mq";
    else if (src === "ph" && (place === "aquarium" || place === "")) key = "ph:aquarium";
    else if (src === "bh1750" || src === "veml7700") key = "lux";
    else if (src === "bme280" && metric === "press") key = "press";
    else if (metric === "hum" && place !== "outdoor") key = "hum:room";
    else if (metric === "temp" || block.kind === "temperature" || src === "ntc" || src === "ds18b20") {
      if (place === "aquarium") key = "temp:aquarium";
      else if (place === "room" || place === "plant") key = "temp:room";
      else if (place === "" && block.kind === "temperature" && src === "ds18b20") key = null;
      else if (place === "") key = "temp:room";
    }
  }
  if (!key || !COMFORT[key]) return null;
  for (const band of COMFORT[key]) if (v <= band.upTo) return { level: band.level, text: band.text, key };
  return null;
}

/* ---------- Lidské chyby čidel (zdraví) ---------- */

/** Vysvětlení, proč čidlo nic neposílá — podle typu zapojení. */
export function sensorTrouble(block) {
  const spec = sensorSpec(block);
  const pin = Number(block && block.pin);
  const pin2 = Number(block && block.pin2);
  const bus = spec ? spec.bus : (block && block.kind === "binary_sensor" ? "digital" : "");
  const tips = [];
  if (bus === "i2c") {
    tips.push("Zkontroluj, že SDA je na GPIO " + pin + " a SCL na GPIO " + pin2 + " (nejsou prohozené?).");
    tips.push("Napájení: VCC na 3V3 a GND na GND.");
    tips.push("V Systému spusť „Hledat čidla“ — uvidíš, jestli se čidlo na sběrnici vůbec ozve.");
  } else if (bus === "dht" || bus === "onewire") {
    tips.push("Datový drátek má být na GPIO " + pin + ".");
    tips.push(bus === "onewire" ? "Chybí rezistor 4,7 kΩ mezi DATA a 3V3?" : "U holého čidla chybí rezistor 10 kΩ mezi DATA a VCC?");
    tips.push("DHT čidla potřebují 2 sekundy po zapnutí — chvíli počkej.");
  } else if (bus === "analog") {
    tips.push("Signál (AOUT) musí být na " + analogPinsText() + " — teď je na GPIO " + pin + ".");
    tips.push("Napětí na pinu nesmí přesáhnout 3,3 V.");
  } else if (bus === "dual") {
    tips.push("Dva datové drátky: GPIO " + pin + " a GPIO " + pin2 + " — nejsou prohozené?");
  } else {
    tips.push("Drátek se signálem má být na GPIO " + pin + ".");
  }
  return tips;
}

function sensorBlock(name, source, pin, extra) {
  return Object.assign({
    kind: "sensor",
    name,
    appearance: "cislo",
    pin,
    pin2: -1,
    source,
    metric: "value",
    offset: 0,
    v4: 3,
    v7: 2.5,
    scale: 1,
    kh: 0
  }, extra || {});
}

export function clamp(value, lo, hi) {
  let a = Number(lo);
  let b = Number(hi);
  if (b < a) {
    const swap = a;
    a = b;
    b = swap;
  }
  const n = Number(value);
  if (Number.isNaN(n)) return a;
  if (n < a) return a;
  if (n > b) return b;
  return n;
}

export function hhmm(mins) {
  let m = Math.round(Number(mins) || 0);
  m = ((m % 1440) + 1440) % 1440;
  const h = Math.floor(m / 60);
  const min = m % 60;
  return String(h).padStart(2, "0") + ":" + String(min).padStart(2, "0");
}

export function minutesFromTime(value) {
  const parts = String(value || "00:00").split(":");
  const h = clamp(parseInt(parts[0], 10) || 0, 0, 23);
  const m = clamp(parseInt(parts[1], 10) || 0, 0, 59);
  return h * 60 + m;
}

export function scaleBoardRgb(block) {
  const br = clamp(Number(block && block.brightness != null ? block.brightness : 100), 0, 100);
  const k = br / 100;
  return {
    r: Math.round(clamp(Number(block && block.r) || 0, 0, 255) * k),
    g: Math.round(clamp(Number(block && block.g) || 0, 0, 255) * k),
    b: Math.round(clamp(Number(block && block.b) || 0, 0, 255) * k),
    brightness: br
  };
}

const BOARD_RGB_FX = new Set(["solid", "blink", "breathe", "off"]);

export function boardRgbEffective(block, simSeconds) {
  const base = scaleBoardRgb(block);
  const fx = BOARD_RGB_FX.has(block && block.rgbEffect) ? block.rgbEffect : "solid";
  if (fx === "off") return { r: 0, g: 0, b: 0, brightness: base.brightness };
  if (fx === "blink") {
    const ms = Math.round(clamp(Number(block.rgbBlinkMs) || 500, 100, 10000));
    const on = Math.floor((Number(simSeconds) || 0) * 1000 / ms) % 2 === 0;
    return on ? base : { r: 0, g: 0, b: 0, brightness: base.brightness };
  }
  if (fx === "breathe") {
    const period = Math.max(0.4, (Number(block.rgbBlinkMs) || 500) * 2 / 1000);
    const t = (Number(simSeconds) || 0) % period;
    const scale = 0.5 + 0.5 * Math.sin((t / period) * Math.PI * 2);
    return {
      r: Math.round(base.r * scale),
      g: Math.round(base.g * scale),
      b: Math.round(base.b * scale),
      brightness: base.brightness
    };
  }
  return base;
}

function pwmOn48ToBoardRgb(block) {
  const v = clamp(Number(block.manualValue) || 50, 0, 100);
  const ch = Math.round((v / 100) * 255);
  let appearance = block.appearance;
  if (appearance === "graf" || appearance === "cislo" || appearance === "posuvnik") appearance = "swatch";
  return {
    kind: "board_rgb",
    pin: BOARD_RGB_PIN,
    r: ch,
    g: ch,
    b: ch,
    brightness: 100,
    rgbEffect: "solid",
    rgbBlinkMs: 500,
    pixelCount: 1,
    pixelIndex: 0,
    rgbAll: false,
    manual: true,
    appearance: appearance || "swatch"
  };
}

export const PWM_CHANNEL_COLORS = ["#e6a23c", "#5dade2", "#7dcea0", "#af7ac5", "#f1948a", "#76d7c4"];

export function pwmGroupMode(block) {
  const m = block && block.mode;
  if (m === "off" || m === "manual" || m === "scheduled") return m;
  return "scheduled";
}

export function pwmGroupModeLabel(mode) {
  if (mode === "off") return "Vypnuto";
  if (mode === "manual") return "Ručně";
  return "Podle křivky";
}

const ZENITH_DEG = 90.833;

function degToRad(d) {
  return (d * Math.PI) / 180;
}

function radToDeg(r) {
  return (r * 180) / Math.PI;
}

function normDeg(d) {
  return ((d % 360) + 360) % 360;
}

function normHours(h) {
  return ((h % 24) + 24) % 24;
}

function dayOfYear(date) {
  const start = Date.UTC(date.getFullYear(), 0, 0);
  const current = Date.UTC(date.getFullYear(), date.getMonth(), date.getDate());
  return Math.floor((current - start) / 86400000);
}

function sunEventUtcHours(date, lat, lon, sunrise) {
  const lonHour = lon / 15;
  const approx = dayOfYear(date) + ((sunrise ? 6 : 18) - lonHour) / 24;
  const meanAnomaly = 0.9856 * approx - 3.289;
  const trueLon = normDeg(
    meanAnomaly + 1.916 * Math.sin(degToRad(meanAnomaly)) + 0.02 * Math.sin(degToRad(2 * meanAnomaly)) + 282.634
  );
  let ra = normDeg(radToDeg(Math.atan(0.91764 * Math.tan(degToRad(trueLon)))));
  ra += Math.floor(trueLon / 90) * 90 - Math.floor(ra / 90) * 90;
  ra /= 15;
  const sinDec = 0.39782 * Math.sin(degToRad(trueLon));
  const cosDec = Math.cos(Math.asin(sinDec));
  const cosHa =
    (Math.cos(degToRad(ZENITH_DEG)) - sinDec * Math.sin(degToRad(lat))) / (cosDec * Math.cos(degToRad(lat)));
  if (cosHa < -1 || cosHa > 1) return null;
  const ha = sunrise ? 360 - radToDeg(Math.acos(cosHa)) : radToDeg(Math.acos(cosHa));
  const lmt = ha / 15 + ra - 0.06571 * approx - 6.622;
  return normHours(lmt - lonHour);
}

export function calculateAnalogDaylightWindow(date, lat, lon) {
  const la = Number(lat);
  const lo = Number(lon);
  const fallback = { sunriseMinute: 6 * 60, sunsetMinute: 18 * 60, approximate: true };
  if (!Number.isFinite(la) || !Number.isFinite(lo) || la < -90 || la > 90 || lo < -180 || lo > 180) return fallback;
  const utcOff = -date.getTimezoneOffset();
  const sr = sunEventUtcHours(date, la, lo, true);
  const ss = sunEventUtcHours(date, la, lo, false);
  if (sr === null || ss === null) return fallback;
  const toLocal = (h) => Math.round(normHours(h + utcOff / 60) * 60) % 1440;
  const sunriseMinute = toLocal(sr);
  const sunsetMinute = toLocal(ss);
  if (sunriseMinute >= sunsetMinute) return fallback;
  return { sunriseMinute, sunsetMinute, approximate: false };
}

export function pwmGroupDaylightShiftMinutes(group, date = new Date()) {
  if (!group || !group.daylight) return 0;
  const win = calculateAnalogDaylightWindow(date, group.lat, group.lon);
  const mid = (win.sunriseMinute + win.sunsetMinute) / 2;
  return Math.round(mid - 720);
}

export function shiftCurvePoints(points, shiftMin) {
  const sh = Math.round(Number(shiftMin) || 0);
  if (!sh || !points || !points.length) return points || [];
  const norm = (t) => {
    let m = (Math.round(Number(t) || 0) + sh) % 1440;
    if (m < 0) m += 1440;
    return m;
  };
  const next = points.map((p) => ({ t: norm(p.t), v: Number(p.v) || 0 }));
  next.sort((a, b) => a.t - b.t);
  const uniq = [];
  for (const p of next) {
    if (uniq.length && uniq[uniq.length - 1].t === p.t) uniq[uniq.length - 1] = p;
    else uniq.push(p);
  }
  return uniq;
}

export const PWM_GROUP_SCHEDULE_PRESETS = [
  {
    id: "den",
    name: "Den",
    points: [
      { t: 0, v: 0 },
      { t: 480, v: 0 },
      { t: 510, v: 100 },
      { t: 1200, v: 100 },
      { t: 1230, v: 0 },
      { t: 1439, v: 0 }
    ]
  },
  {
    id: "usvit",
    name: "Úsvit",
    points: [
      { t: 0, v: 0 },
      { t: 300, v: 0 },
      { t: 360, v: 25 },
      { t: 420, v: 80 },
      { t: 480, v: 100 },
      { t: 540, v: 45 },
      { t: 600, v: 0 },
      { t: 1439, v: 0 }
    ]
  },
  {
    id: "poledne",
    name: "Poledne",
    points: [
      { t: 0, v: 0 },
      { t: 480, v: 0 },
      { t: 540, v: 50 },
      { t: 720, v: 100 },
      { t: 900, v: 50 },
      { t: 960, v: 0 },
      { t: 1439, v: 0 }
    ]
  },
  {
    id: "noc",
    name: "Noc",
    points: [
      { t: 0, v: 8 },
      { t: 360, v: 8 },
      { t: 420, v: 0 },
      { t: 1260, v: 0 },
      { t: 1320, v: 8 },
      { t: 1439, v: 8 }
    ]
  }
];

function pwmCurveChannelScale(curve) {
  const pts = curve && curve.points;
  if (!pts || !pts.length) return 100;
  return Math.max(1, ...pts.map((p) => Number(p.v) || 0));
}

export function applyPwmGroupSchedulePreset(config, groupId, presetId) {
  const group = config.blocks.find((b) => b.id === groupId && b.kind === "pwm_group");
  const preset = PWM_GROUP_SCHEDULE_PRESETS.find((p) => p.id === presetId);
  if (!group) return "Skupina neexistuje.";
  if (!preset) return "Neznámý profil dne.";
  let applied = 0;
  for (const mid of group.members || []) {
    const m = config.blocks.find((b) => b.id === mid);
    if (!m || m.kind !== "pwm_curve") continue;
    const scale = pwmCurveChannelScale(m);
    m.points = preset.points.map((p) => ({
      t: p.t,
      v: Math.round(clamp((Number(p.v) / 100) * scale, 0, 100) * 10) / 10
    }));
    m.manual = false;
    applied++;
  }
  if (!applied) return "Ve skupině musí být aspoň jedna denní křivka.";
  group.mode = "scheduled";
  return "";
}

const COMPOSER_PRESET_ALIAS = { day: "den", dawn: "usvit", noon: "poledne", night: "noc" };

export function applyComposerPreset(group, config, presetId) {
  if (!group || group.kind !== "pwm_group" || !config) return false;
  const id = COMPOSER_PRESET_ALIAS[presetId] || presetId;
  return !applyPwmGroupSchedulePreset(config, group.id, id);
}

function pwmGroupOfMember(config, memberId) {
  for (const b of config.blocks) {
    if (b.kind !== "pwm_group" || !Array.isArray(b.members)) continue;
    if (b.members.indexOf(memberId) >= 0) return b;
  }
  return null;
}

export function effectiveCurvePoints(config, block) {
  if (!block || block.kind !== "pwm_curve") return block.points || [];
  const grp = pwmGroupOfMember(config, block.id);
  if (!grp || !grp.daylight) return block.points || [];
  const shift = pwmGroupDaylightShiftMinutes(grp);
  return shiftCurvePoints(block.points, shift);
}

function pwmMemberAfterGroup(config, memberId, out, manual) {
  const grp = pwmGroupOfMember(config, memberId);
  if (!grp) return { out, manual };
  const mode = pwmGroupMode(grp);
  if (mode === "off") return { out: 0, manual: true };
  if (mode === "manual") {
    const m = config.blocks.find((x) => x.id === memberId);
    return { out: clamp(Number(m && m.manualValue) || 0, 0, 100), manual: true };
  }
  return { out, manual: false };
}

export function migrateConfig(config) {
  if (!config || !Array.isArray(config.blocks)) return false;
  const pwmOn48 = config.blocks.filter(
    (b) => (b.kind === "pwm_curve" || b.kind === "pwm_map") && Number(b.pin) === BOARD_RGB_PIN
  );
  if (!pwmOn48.length) return false;
  let changed = false;
  const haveRgb = config.blocks.some((b) => b.kind === "board_rgb");
  const dropIds = new Set();
  if (!haveRgb) {
    Object.assign(pwmOn48[0], pwmOn48ToBoardRgb(pwmOn48[0]));
    changed = true;
    for (let i = 1; i < pwmOn48.length; i++) dropIds.add(pwmOn48[i].id);
  } else {
    for (const b of pwmOn48) dropIds.add(b.id);
  }
  if (dropIds.size) {
    config.blocks = config.blocks.filter((b) => !dropIds.has(b.id));
    changed = true;
  }
  for (const b of config.blocks) {
    if (b.kind !== "pwm_group" || !Array.isArray(b.members)) continue;
    const next = b.members.filter((mid) => !dropIds.has(mid));
    if (next.length !== b.members.length) {
      b.members = next;
      changed = true;
    }
  }
  return changed;
}

export function rgbToHex(r, g, b) {
  const h = (n) => Math.round(clamp(n, 0, 255)).toString(16).padStart(2, "0");
  return "#" + h(r) + h(g) + h(b);
}

export function scheduleWeekdayOn(weekdays, date = new Date()) {
  const mask = Number(weekdays);
  const bits = Number.isFinite(mask) ? (mask & 127) : 127;
  const jsDay = date.getDay(); // 0=Sun
  const bit = jsDay === 0 ? 6 : jsDay - 1; // Mon=0 .. Sun=6
  return ((bits >> bit) & 1) === 1;
}

export function pinRole(block) {
  if (!block) return "none";
  if (block.kind === "rule" || block.kind === "pwm_group" || block.kind === "schedule" || block.kind === "notify") return "none";
  if (block.kind === "analog_channel") return block.input ? "none" : "exclusive";  // bez hubu = přímý GPIO
  if (block.kind === "board_rgb") return "exclusive";
  if (block.kind === "cover" || block.kind === "motor" || block.kind === "stepper") return "dual";
  if (block.kind === "pixel_strip") return "exclusive";
  if (block.kind === "binary_sensor") return "exclusive";
  if (block.kind === "i2c_bus" || block.kind === "ads1115") return "i2c";
  if (block.kind === "onewire_bus") return "exclusive";
  if (block.kind === "spi_bus" || block.kind === "analog_mux") return "exclusive";
  if (block.busId) {
    // SPI displej a MAX31855/65 si i se sběrnicí drží vlastní piny (stejně jako firmware)
    const spiOwn = (block.kind === "display" && ["tm1637", "st7735", "lcd1602_pin", "lcd2004_pin"].includes(block.source)) ||
      (block.kind === "sensor" && (block.source === "max31855" || block.source === "max31865"));
    if (!spiOwn && (block.kind === "sensor" || block.kind === "display" || block.kind === "ads1115" || block.kind === "i2c_expander")) return "none";
  }
  if (block.kind === "i2c_expander") return "i2c";
  if (block.kind === "display") {
    if (block.source === "tm1637" || block.source === "st7735" || block.source === "lcd1602_pin" || block.source === "lcd2004_pin") {
      return "exclusive";
    }
    return "i2c";
  }
  if ((block.kind === "digital_out" || block.kind === "digital_schedule" || block.kind === "thermostat" || block.kind === "doser") && block.expanderId) return "none";
  if (block.kind === "temperature") return block.source === "ds18b20" ? "exclusive" : "none";
  if (block.kind === "sensor") {
    const source = block.source;
    if (source === "dht11" || source === "dht22") return "dht";
    if (source === "sht31" || source === "aht10" || source === "htu21" || source === "ds3231" || source === "bh1750" || source === "veml7700" || source === "vl53l0x" || source === "vl53l1x" || source === "as7341") return "i2c";
    if (source === "ph" || source === "tds" || source === "ntc") return "exclusive";
    if (source === "bme280" || source === "scd40" || source === "ina219" || source === "sht4x" || source === "ina226" || source === "ltr390") return "i2c";
    if (source === "hx711" || source === "hcsr04" || source === "encoder" || UART_SPI.has(source)) return "dual";
    if (source === "soil" || source === "mq" || source === "orp" || source === "ec" || source === "level" || source === "do" || source === "winddir" || source === "flow" || source === "counter") return "exclusive";
    if (KY_SOURCES.has(source)) return "exclusive";
    return "none";
  }
  return "exclusive";
}

export function needsPin(block) {
  return pinRole(block) !== "none";
}

export function isTempSource(block) {
  if (!block) return false;
  if (block.kind === "temperature") return true;
  if (block.kind !== "sensor" || block.metric === "hum") return false;
  if (block.source === "bme280" || block.source === "scd40" || block.source === "ble" || block.source === "espnow") return block.metric === "temp";
  if (block.source === "sht4x") return block.metric === "temp";
  return block.source === "dht11" || block.source === "dht22" || block.source === "sht31" || block.source === "aht10" || block.source === "htu21" || block.source === "ntc" ||
    block.source === "max31855" || block.source === "max31865";
}

export function isValueSource(block) {
  return !!(block && (block.kind === "temperature" || block.kind === "sensor" || block.kind === "analog_channel" || block.kind === "binary_sensor" || block.kind === "schedule"));
}

export function unitOf(block) {
  return watchProfile(block).unit;
}

/** Limits/units/ops from each sensor datasheet or block kind — do not invent free ranges. */
export function watchProfile(block) {
  const none = { mode: "none", unit: "", min: 0, max: 100, step: 0.1, def: 0, def2: 1, ops: "none", label: "Hodnota" };
  if (!block) return none;
  if (block.kind === "digital_out" || block.kind === "digital_schedule" || block.kind === "schedule" || block.kind === "thermostat" || block.kind === "rule" || block.kind === "binary_sensor") {
    return { mode: "binary", unit: "", min: 0, max: 1, step: 1, def: 1, def2: 0, ops: "binary", label: "Stav" };
  }
  if (block.kind === "analog_channel") {
    return { mode: "number", unit: "V", min: 0, max: 5, step: 0.01, def: 1, def2: 3, ops: "number", label: "Napětí" };
  }
  if (block.kind === "pwm_curve" || block.kind === "pwm_map") {
    return { mode: "number", unit: "%", min: 0, max: 100, step: 1, def: 50, def2: 80, ops: "number", label: "Jas" };
  }
  if (block.kind === "motor") {
    return { mode: "number", unit: "%", min: -100, max: 100, step: 1, def: 50, def2: 80, ops: "number", label: "Otáčky" };
  }
  if (isMotionKind(block)) {
    return { mode: "number", unit: "%", min: 0, max: 100, step: 1, def: 50, def2: 80, ops: "number", label: "Poloha" };
  }
  if (block.kind === "display") return none;
  if (isDistanceSensor(block) && block.mode === "pct") {
    return { mode: "number", unit: "%", min: 0, max: 100, step: 1, def: 20, def2: 80, ops: "number", label: "Naplnění" };
  }
  if (isDistanceSensor(block) && block.mode === "level") {
    const far = Math.max(1, Number(block.inMin) || 100);
    return { mode: "number", unit: "cm", min: 0, max: far, step: 0.1, def: Math.round(far * 0.2), def2: Math.round(far * 0.8), ops: "number", label: "Výška" };
  }
  if (block.kind === "sensor" && block.source === "encoder") {
    const lo = Math.min(Number(block.inMin) || 0, Number(block.inMax ?? 100));
    const hi = Math.max(Number(block.inMin) || 0, Number(block.inMax ?? 100));
    const st = Number(block.scale) || 1;
    return { mode: "number", unit: "", min: lo, max: hi, step: st, def: lo + (hi - lo) / 2, def2: lo + (hi - lo) * 0.8, ops: "number", label: "Hodnota" };
  }
  if (block.kind === "sensor" && V3_SOURCES.has(block.source)) {
    const m = specMetric(block);
    if (m) return { mode: "number", unit: m.unit, min: m.min, max: m.max, step: m.step, def: m.def, def2: m.def2, ops: "number", label: m.label };
  }
  if (block.kind === "sensor" && block.metric === "hum") {
    if (block.source === "dht11") {
      return { mode: "number", unit: "%", min: 20, max: 90, step: 1, def: 50, def2: 70, ops: "number", label: "Vlhkost" };
    }
    return { mode: "number", unit: "%", min: 0, max: 100, step: 1, def: 50, def2: 70, ops: "number", label: "Vlhkost" };
  }
  if (block.kind === "sensor") {
    switch (block.source) {
      case "ph":
        return { mode: "number", unit: "pH", min: 0, max: 14, step: 0.01, def: 7, def2: 7.5, ops: "number", label: "pH" };
      case "tds":
        return { mode: "number", unit: "ppm", min: 0, max: 1000, step: 1, def: 400, def2: 700, ops: "number", label: "TDS" };
      case "bh1750":
        return { mode: "number", unit: "lx", min: 0, max: 65535, step: 1, def: 300, def2: 1000, ops: "number", label: "Osvětlení" };
      case "veml7700":
        return { mode: "number", unit: "lx", min: 0, max: 140000, step: 1, def: 300, def2: 1000, ops: "number", label: "Osvětlení" };
      case "vl53l0x":
        return { mode: "number", unit: "cm", min: 2, max: 200, step: 0.1, def: 30, def2: 100, ops: "number", label: "Vzdálenost" };
      case "vl53l1x":
        return { mode: "number", unit: "cm", min: 2, max: 400, step: 0.1, def: 50, def2: 200, ops: "number", label: "Vzdálenost" };
      case "as7341":
        return { mode: "number", unit: "µmol", min: 0, max: 4000, step: 1, def: 100, def2: 500, ops: "number", label: "PAR" };
      case "dht11":
        return { mode: "number", unit: "°C", min: 0, max: 50, step: 0.1, def: 25, def2: 28, ops: "number", label: "Teplota" };
      case "dht22":
        return { mode: "number", unit: "°C", min: -40, max: 80, step: 0.1, def: 25, def2: 28, ops: "number", label: "Teplota" };
      case "sht31":
        return { mode: "number", unit: "°C", min: -40, max: 125, step: 0.1, def: 25, def2: 28, ops: "number", label: "Teplota" };
      case "ntc":
        return { mode: "number", unit: "°C", min: -20, max: 80, step: 0.1, def: 25, def2: 28, ops: "number", label: "Teplota" };
      default:
        break;
    }
  }
  if (block.kind === "temperature" || isTempSource(block)) {
    if (block.source === "ds18b20") {
      return { mode: "number", unit: "°C", min: -55, max: 125, step: 0.1, def: 25, def2: 28, ops: "number", label: "Teplota" };
    }
    return { mode: "number", unit: "°C", min: -40, max: 125, step: 0.1, def: 25, def2: 28, ops: "number", label: "Teplota" };
  }
  return none;
}

export function canWatchNumeric(block) {
  if (!block) return false;
  const p = watchProfile(block);
  return p.mode === "number";
}

export function sourceLabel(block) {
  const names = {
    sim: "Simulace",
    ds18b20: "DS18B20",
    ble: "Bluetooth",
    espnow: "Jiná deska",
    dht11: "DHT11",
    dht22: "DHT22",
    sht31: "SHT31",
    ph: "pH",
    tds: "TDS",
    ntc: "NTC",
    bh1750: "BH1750",
    veml7700: "VEML7700",
    vl53l0x: "VL53L0X",
    vl53l1x: "VL53L1X",
    as7341: "AS7341",
    bme280: "BME280",
    scd40: "SCD40",
    ina219: "INA219",
    soil: "Půda",
    mq: "MQ plyn",
    sound: "Zvuk",
    pulse: "Tep",
    joystick: "Joystick",
    ir: "IR přijímač",
    hx711: "HX711",
    hcsr04: "HC-SR04 / SRF05",
    flow: "Průtok",
    ssd1306: "OLED"
  };
  return names[block && block.source] || "Čidlo";
}

export function curveValue(points, minute) {
  if (!points || !points.length) return 0;
  const pts = points.map((p) => ({ t: Number(p.t), v: Number(p.v) })).sort((a, b) => a.t - b.t);
  if (minute <= pts[0].t) return pts[0].v;
  if (minute >= pts[pts.length - 1].t) return pts[pts.length - 1].v;
  for (let i = 0; i < pts.length - 1; i++) {
    const a = pts[i];
    const b = pts[i + 1];
    if (minute >= a.t && minute <= b.t) {
      const span = b.t - a.t;
      if (span <= 0) return b.v;
      const k = (minute - a.t) / span;
      return a.v + (b.v - a.v) * k;
    }
  }
  return pts[pts.length - 1].v;
}

export function segmentText(points, minute) {
  if (!points || !points.length) return "Bez bodů";
  const pts = points.map((p) => ({ t: Number(p.t), v: Number(p.v) })).sort((a, b) => a.t - b.t);
  if (minute < pts[0].t) return "Do " + hhmm(pts[0].t) + " drží " + Math.round(pts[0].v) + " %";
  if (minute >= pts[pts.length - 1].t) {
    return "Od " + hhmm(pts[pts.length - 1].t) + " drží " + Math.round(pts[pts.length - 1].v) + " %";
  }
  for (let i = 0; i < pts.length - 1; i++) {
    const a = pts[i];
    const b = pts[i + 1];
    if (minute >= a.t && minute <= b.t) {
      if (Math.abs(a.v - b.v) < 0.5) return hhmm(a.t) + "–" + hhmm(b.t) + " drží " + Math.round(a.v) + " %";
      return hhmm(a.t) + "–" + hhmm(b.t) + (a.v < b.v ? " stoupá" : " klesá");
    }
  }
  return "";
}

export function inWindow(minute, start, end) {
  const m = ((Math.floor(minute) % 1440) + 1440) % 1440;
  const s = ((Math.floor(start) % 1440) + 1440) % 1440;
  const e = ((Math.floor(end) % 1440) + 1440) % 1440;
  if (s === e) return false;
  if (s < e) return m >= s && m < e;
  return m >= s || m < e;
}

export function weekdayOk(mask, date) {
  const m = Number(mask);
  if (!m || m === 127) return true;
  const d = date instanceof Date ? date : new Date();
  const dow = (d.getDay() + 6) % 7;
  return (m & (1 << dow)) !== 0;
}

export function scheduleOn(windows, minute, weekdays, nowDate) {
  if (!weekdayOk(weekdays, nowDate)) return false;
  return (windows || []).some((w) => inWindow(minute, w.start, w.end));
}

export function windowsText(windows) {
  if (!windows || !windows.length) return "Bez intervalů";
  return windows.map((w) => hhmm(w.start) + "–" + hhmm(w.end)).join(", ");
}

export function mapRange(x, inMin, inMax, outMin, outMax) {
  const a = Number(inMin);
  const b = Number(inMax);
  const c = Number(outMin);
  const d = Number(outMax);
  if (!(b > a)) return c;
  if (x <= a) return c;
  if (x >= b) return d;
  return c + (d - c) * ((x - a) / (b - a));
}

export function thermostatNext(outputOn, temp, target, hysteresis, mode, tmin, tmax) {
  let lo = Number(tmin);
  let hi = Number(tmax);
  if (hi < lo) {
    const swap = lo;
    lo = hi;
    hi = swap;
  }
  let t = Number(target);
  if (t < lo) t = lo;
  if (t > hi) t = hi;
  const h = Math.max(0, Number(hysteresis) || 0);
  let on = !!outputOn;
  if (mode === "cool") {
    if (temp >= t + h) on = true;
    else if (temp <= t - h) on = false;
    if (temp <= lo) on = false;
  } else {
    if (temp <= t - h) on = true;
    else if (temp >= t + h) on = false;
    if (temp >= hi) on = false;
  }
  return on;
}

export function simTemp(seconds) {
  return 23.5 + 3 * Math.sin((Number(seconds) / 120) * Math.PI * 2);
}

export function xOf(minute) {
  return (clamp(minute, 0, 1440) / 1440) * CURVE_W;
}

export function yOf(value) {
  return CURVE_H - (clamp(value, 0, 100) / 100) * (CURVE_H - 16) - 8;
}

export function curvePath(points) {
  if (!points || !points.length) return "";
  const pts = points.map((p) => ({ t: Number(p.t), v: Number(p.v) })).sort((a, b) => a.t - b.t);
  const seq = [{ t: 0, v: pts[0].v }, ...pts, { t: 1440, v: pts[pts.length - 1].v }];
  return seq.map((p, i) => (i === 0 ? "M" : "L") + xOf(p.t).toFixed(1) + " " + yOf(p.v).toFixed(1)).join(" ");
}

export function validate(config) {
  if (!config || !Array.isArray(config.blocks)) return "Chybí seznam prvků.";
  if (config.blocks.length > 32) return "Nejvýše 32 prvků.";
  // limity desky, které se dřív potichu přeskočily (firmware: 8 zpráv, 16 automatických vypnutí / denních limitů)
  if (config.blocks.filter((b) => b && b.kind === "notify").length > 8) return "Nejvýše 8 karet se zprávou do mobilu.";
  if (config.blocks.filter((b) => b && b.kind === "digital_out" && Number(b.autoOffSec) > 0).length > 16) return "Automatické vypnutí může mít nejvýše 16 výstupů.";
  if (config.blocks.filter((b) => b && b.kind === "digital_out" && Number(b.dayMaxMin) > 0).length > 16) return "Denní limit může mít nejvýše 16 výstupů.";
  setBoard(boardOf(config));
  if (config.storage === "noota" || (config.storage === "ble" && bleNeedsVariant(boardOf(config)))) config.storage = String(config.storage);
  else delete config.storage;
  if (config.espnow != null) {
    const e = config.espnow;
    if (typeof e !== "object") return "Nastavení ESP-NOW je poškozené.";
    e.share = !!e.share;
    e.name = String(e.name || "").slice(0, 23);
    e.group = String(e.group || "").slice(0, 24);
  }
  for (const b of config.blocks) normalizeLog(b);
  {
    const need = logTotalBytes(config), have = logBudgetBytes(boardOf(config), config.storage);
    if (need > have) return "Záznamy (logy) se nevejdou do paměti desky: potřebují " + fmtBytes(need) + ", pro záznamy je " + fmtBytes(have) + ". Zkrať dobu uchování nebo prodluž interval.";
  }
  const kinds = new Set([
    "pwm_curve", "pwm_map", "pwm_group", "board_rgb", "pixel_strip",
    "digital_out", "digital_schedule", "schedule",
    "temperature", "thermostat", "sensor", "binary_sensor",
    "ads1115", "analog_mux", "analog_channel",
    "display", "rule", "i2c_expander", "i2c_bus", "onewire_bus", "spi_bus", "doser", "notify", "buzzer",
    ...MOTION_KINDS
  ]);
  let boardRgbCount = 0;
  const sensorSources = new Set(["dht11", "dht22", "sht31", "aht10", "htu21", "ds3231", "ph", "tds", "ntc", "bh1750", "veml7700", "vl53l0x", "vl53l1x", "as7341", ...V3_SOURCES]);
  const displaySources = new Set(["ssd1306", "tm1637", "lcd1602", "lcd2004", "lcd1602_pin", "lcd2004_pin", "st7735"]);
  const expanderIds = new Set(config.blocks.filter((b) => b.kind === "i2c_expander").map((b) => b.id));
  const ids = new Set();
  const exclusive = new Map();
  const dhtPins = new Map();
  const uartShared = new Map();
  let bus = null;
  for (const b of config.blocks) {
    if (!b.id || ids.has(b.id)) return "Duplicitní nebo prázdný prvek.";
    // jen písmena, číslice, _ a - (stránka id vkládá do výběrů CSS — uvozovka nebo ] by ji shodila)
    if (!/^[A-Za-z0-9_-]{1,16}$/.test(String(b.id))) return "Prvek „" + (b.name || b.id) + "“ má neplatné označení.";
    ids.add(b.id);
    if (!b.name || !String(b.name).trim()) return "Prvek nemá název.";
    if (!kinds.has(b.kind)) return "Neznámý typ prvku.";
    if (b.kind === "board_rgb") {
      boardRgbCount += 1;
      if (boardRgbCount > 1) return "Vestavěnou RGB LED lze mít jen jednou.";
      if (BOARD_RGB_PIN < 0) return "Deska " + currentBoard().name + " nemá barevnou LED — použij LED pásek (katalog Signál) na volném pinu.";
      b.pin = currentBoard().rgb.includes(Number(b.pin)) ? Number(b.pin) : BOARD_RGB_PIN;
      b.r = Math.round(clamp(Number(b.r) || 0, 0, 255));
      b.g = Math.round(clamp(Number(b.g) || 0, 0, 255));
      b.b = Math.round(clamp(Number(b.b) || 0, 0, 255));
      b.brightness = Math.round(clamp(Number(b.brightness != null ? b.brightness : 100), 0, 100));
      b.rgbEffect = BOARD_RGB_FX.has(b.rgbEffect) ? b.rgbEffect : "solid";
      b.rgbBlinkMs = Math.round(clamp(Number(b.rgbBlinkMs) || 500, 100, 10000));
      b.pixelCount = Math.round(clamp(Number(b.pixelCount) || 1, 1, 64));
      b.pixelIndex = Math.round(clamp(Number(b.pixelIndex) || 0, 0, b.pixelCount - 1));
      b.rgbAll = !!b.rgbAll;
      b.manual = true;
    }
    if ((b.kind === "pwm_curve" || b.kind === "pwm_map") && currentBoard().rgb.includes(Number(b.pin))) {
      return "GPIO " + b.pin + " je jen pro prvek Signalní LED desky (katalog Signál) — ne pro PWM.";
    }
    if (b.kind === "sensor" && !sensorSources.has(b.source)) return "Neznámé čidlo u „" + b.name + "“.";
    if (b.kind === "sensor" && b.source === "espnow") {
      const r = String(b.remote || "").trim();
      if (r) {
        const fixed = r.slice(0, 17).toUpperCase() + r.slice(17);
        if (!REMOTE_RE.test(fixed)) return "„" + b.name + "“: vyber kartu z jiné desky tlačítkem Najít (tvar AA:BB:CC:DD:EE:FF/id).";
        b.remote = fixed;
      } else b.remote = "";
      if (b.metric !== "temp" && b.metric !== "hum") b.metric = "value";
      b.pin = -1;
    }
    if (b.kind === "sensor" && b.source === "ble") {
      if (currentBoard().bleOff) return "„" + b.name + "“: " + currentBoard().bleOff;
      if (!boardCanBle(boardOf(config))) return "„" + b.name + "“: deska " + currentBoard().name + " nemá Bluetooth. Vyber jinou desku, nebo čidlo smaž.";
      if (!boardHasBle(boardOf(config), config.storage)) return "„" + b.name + "“: Bluetooth na desce " + currentBoard().name + " potřebuje variantu firmwaru „S Bluetooth“ (Systém → Rozdělení paměti), nebo čidlo smaž.";
      if (b.bleAddr) {
        const a = normBleAddr(b.bleAddr);
        if (!a) return "„" + b.name + "“: adresa Bluetooth musí mít 12 znaků 0–9 a A–F, např. A4:C1:38:12:34:56.";
        b.bleAddr = a;
      } else b.bleAddr = "";
      b.pin = -1;
    }
    if (b.kind === "display" && b.source && !displaySources.has(b.source)) return "Neznámý displej u „" + b.name + "“.";
    if (b.kind === "i2c_expander") {
      const a = Math.round(Number(b.offset != null ? b.offset : b.i2cAddr) || 32);
      if (a < 3 || a > 119) return "Neplatná I2C adresa u „" + b.name + "“.";
      b.offset = a;
      if (b.source !== "pcf8574" && b.source !== "pcf8575") b.source = "pcf8574";
    }
    if (b.expanderId) {
      if (!expanderIds.has(b.expanderId)) return "„" + b.name + "“ nemá platný expandér.";
      const ch = Number(b.channel);
      if (ch < 0 || ch > 15) return "Kanál expandéru u „" + b.name + "“ musí být 0–15.";
      b.channel = Math.round(ch);
      b.pin = -1;
    }
    if (b.kind === "servo") normalizeServo(b);
    if (b.kind === "cover") normalizeCover(b);
    if (b.kind === "buzzer") normalizeBuzzer(b);
    if (b.kind === "motor") normalizeMotor(b);
    if (b.kind === "stepper") normalizeStepper(b);
    if (b.kind === "sensor" && b.source === "encoder") normalizeEncoder(b);
    if (b.kind === "analog_channel") normalizeAnalogChannel(b);
    if (b.kind === "sensor" && b.source === "counter") normalizeCounter(b);
    if (isDistanceSensor(b)) normalizeDistance(b);
    if (b.kind === "digital_out") {
      if (clampPulseMs(b.pulseMs)) b.pulseMs = clampPulseMs(b.pulseMs); else delete b.pulseMs;
      if (clampAutoOffSec(b.autoOffSec) && !b.pulseMs) b.autoOffSec = clampAutoOffSec(b.autoOffSec); else delete b.autoOffSec;
    }
    if (b.kind === "pwm_curve" || b.kind === "pwm_map") {
      b.fadeMs = Math.round(clamp(Number(b.fadeMs) || 0, 0, 600000));
      b.fadeStep = Math.round(clamp(Number(b.fadeStep) || 0, 0, 100));
      b.fadeStepMs = Math.round(clamp(Number(b.fadeStepMs) || 0, 0, 60000));
    }
    const role = pinRole(b);
    if (role !== "none") {
      const pin = Number(b.pin);
      const pinOk = b.kind === "board_rgb" ? currentBoard().rgb.includes(pin) : USABLE.includes(pin) || (b.kind === "pixel_strip" && currentBoard().rgb.includes(pin));
      if (!pinOk) return "GPIO " + b.pin + " u „" + b.name + "“ na desce " + currentBoard().name + " nelze použít. Volné jsou GPIO " + pinListText(USABLE) + ".";
      if (b.kind !== "board_rgb" && !(b.kind === "pixel_strip" && currentBoard().rgb.includes(pin))) {
        if (pinInputOnly(pin) && !pinMayBeInputOnly(b, 1)) return "GPIO " + pin + " umí jen vstup — „" + b.name + "“ potřebuje pin, který umí i výstup.";
        if ((role === "dual" || role === "i2c") && pinInputOnly(b.pin2) && !pinMayBeInputOnly(b, 2)) return "GPIO " + b.pin2 + " umí jen vstup — u „" + b.name + "“ nejde.";
        if (pinNeedsAnalog(b) && !pinAnalog(pin)) return "„" + b.name + "“ měří napětí — na desce " + currentBoard().name + " to jde jen na " + analogPinsText() + ".";
      }
      if (role === "i2c") {
        const scl = Number(b.pin2);
        if (!USABLE.includes(scl)) return "SCL u „" + b.name + "“ nelze použít.";
        if (scl === pin) return "SDA a SCL u „" + b.name + "“ musí být různé.";
        if (bus && (bus.sda !== pin || bus.scl !== scl)) return "I2C může být jen jedna sběrnice. „" + bus.name + "“ a „" + b.name + "“ se liší.";
        bus = { sda: pin, scl, name: b.name };
      } else if (role === "dual") {
        const p2 = Number(b.pin2);
        if (!USABLE.includes(p2)) return "Druhý pin u „" + b.name + "“ nelze použít.";
        if (p2 === pin) return "„" + b.name + "“ potřebuje dva různé piny.";
        // Víc karet z jednoho UART čidla (např. PZEM: výkon + napětí) sdílí stejné RX/TX — deska je čte jednou.
        const uartKey = UART_ONLY.has(b.source) ? pin + ":" + p2 : "";
        const sharedUart = uartKey && uartShared.get(uartKey) === b.source;
        if (uartKey) uartShared.set(uartKey, b.source);
        if (!sharedUart) for (const p of [pin, p2]) {
          if (exclusive.has(p)) return "GPIO " + p + " je u „" + exclusive.get(p) + "“ i u „" + b.name + "“.";
          exclusive.set(p, b.name);
        }
      } else if (role === "dht") {
        const prev = dhtPins.get(pin);
        if (prev && prev.source !== b.source) return "GPIO " + pin + " je u „" + prev.name + "“ i u „" + b.name + "“.";
        dhtPins.set(pin, { source: b.source, name: b.name });
      } else if (exclusive.has(pin)) {
        return "GPIO " + pin + " je u „" + exclusive.get(pin) + "“ i u „" + b.name + "“.";
      } else exclusive.set(pin, b.name);
    }
    const exList = extraPins(b);
    for (const p of exList) {
      if (!USABLE.includes(p)) return "GPIO " + p + " u „" + b.name + "“ na desce " + currentBoard().name + " nelze použít.";
      const which = b.kind === "spi_bus" && p === Number(b.v4 ?? b.miso) ? 5 : p === Number(b.pin4) && b.kind === "stepper" ? 4 : 3;
      if (pinInputOnly(p) && !pinMayBeInputOnly(b, which)) return "GPIO " + p + " umí jen vstup — u „" + b.name + "“ nejde.";
      if (p === Number(b.pin) || (!exList.includes(Number(b.pin2)) && p === Number(b.pin2)) || exList.indexOf(p) !== exList.lastIndexOf(p)) return "„" + b.name + "“ má jeden pin dvakrát.";
      if (exclusive.has(p)) return "GPIO " + p + " je u „" + exclusive.get(p) + "“ i u „" + b.name + "“.";
      exclusive.set(p, b.name);
    }
    if (b.kind === "thermostat") {
      const src = config.blocks.find((x) => x.id === b.input && isTempSource(x));
      if (!src) return "„" + b.name + "“ nemá teploměr.";
    }
    if (b.kind === "pwm_map") {
      const src = config.blocks.find((x) => x.id === b.input && isValueSource(x));
      if (!src) return "„" + b.name + "“ nemá vstup.";
      if (!(Number(b.inMax) > Number(b.inMin))) return "„" + b.name + "“ má horní hodnotu nižší než spodní.";
    }
    if (b.kind === "pwm_curve" && (b.points || []).length > 48) return "Příliš mnoho bodů křivky.";
    if (b.kind === "digital_schedule" && (b.windows || []).length > 24) return "Příliš mnoho intervalů.";
    if (b.kind === "pwm_group") {
      const members = Array.isArray(b.members) ? b.members : [];
      if (members.length > 12) return "„" + b.name + "“ má příliš mnoho kanálů.";
      const gm = b.mode;
      if (gm && gm !== "off" && gm !== "scheduled" && gm !== "manual") {
        return "„" + b.name + "“ má neplatný režim skupiny.";
      }
      if (!gm) b.mode = "scheduled";
      b.daylight = !!b.daylight;
      if (b.daylight) {
        b.lat = Number(b.lat);
        b.lon = Number(b.lon);
        if (!Number.isFinite(b.lat) || b.lat < -90 || b.lat > 90) {
          return "„" + b.name + "“ má neplatnou zeměpisnou šířku.";
        }
        if (!Number.isFinite(b.lon) || b.lon < -180 || b.lon > 180) {
          return "„" + b.name + "“ má neplatnou zeměpisnou délku.";
        }
      }
      b.daylight = !!b.daylight;
      b.lat = clamp(Number(b.lat) || 0, -90, 90);
      b.lon = clamp(Number(b.lon) || 0, -180, 180);
      for (const mid of members) {
        const m = config.blocks.find((x) => x.id === mid);
        if (!m || (m.kind !== "pwm_curve" && m.kind !== "pwm_map")) {
          return "„" + b.name + "“ má neplatný kanál.";
        }
      }
    }
    if (b.also != null && b.also !== "") {
      const o = config.blocks.find((x) => x.id === b.also);
      if (!(b.kind === "sensor" || b.kind === "temperature") || !o || o.id === b.id || !(o.kind === "sensor" || o.kind === "temperature")) {
        return "„" + b.name + "“ má v kartě ukazovat čidlo, které neexistuje.";
      }
    }
    if (b.kind === "display") {
      const members = Array.isArray(b.members) ? b.members : [];
      if (members.length > 12) return "Displej má nejvýše 12 řádků.";
      const ok = new Set(["temperature", "sensor", "pwm_curve", "pwm_map", "pwm_group", "board_rgb", "digital_out", "digital_schedule", "thermostat", "doser", "rule"]);  // rule: displej ukazuje běžící časovač automatizace (stránka ho nabízí, deska umí)
      for (const mid of members) {
        const m = config.blocks.find((x) => x.id === mid);
        if (!m || !ok.has(m.kind)) return "OLED má neplatný řádek.";
      }
      const lay = b.layout;
      if (lay && !Array.isArray(lay) && Array.isArray(lay.items)) {
        if (lay.items.length > 16) return "Návrh displeje má nejvýše 16 prvků.";
        const types = new Set(["time", "date", "value", "name", "text"]);
        for (const it of lay.items) {
          if (!it || !types.has(it.type)) return "Návrh displeje má neznámý prvek.";
          const x = Number(it.x), y = Number(it.y), size = Number(it.size || 1);
          if (!Number.isInteger(x) || x < 0 || x > 127 || !Number.isInteger(y) || y < 0 || y > 63) return "Prvek displeje je mimo plochu 128 × 64.";
          if (!Number.isInteger(size) || size < 1 || size > 4) return "Velikost prvku displeje je 1 až 4.";
          if ((it.type === "value" || it.type === "name") && !config.blocks.some((x2) => x2.id === it.id && x2.id !== b.id)) {
            return "Prvek displeje ukazuje kartu, která neexistuje.";
          }
          if (it.type === "text" && String(it.text || "").length > 40) return "Text na displeji má nejvýše 40 znaků.";
        }
      }
    }
  }
  if (bus && (exclusive.has(bus.sda) || exclusive.has(bus.scl) || dhtPins.has(bus.sda) || dhtPins.has(bus.scl))) {
    return "GPIO sběrnice I2C je už použité jiným prvkem.";
  }
  for (const [pin, info] of dhtPins) {
    if (exclusive.has(pin)) return "GPIO " + pin + " je u „" + exclusive.get(pin) + "“ i u „" + info.name + "“.";
  }
  const ops = new Set(["gt", "lt", "gte", "lte", "eq", "on", "off", "lost"]);
  const acts = new Set(["pwm", "on", "off", "own", "rgb", "dose"]);
  const fns = new Set([
    "and", "or", "xor", "nand", "nor", "not", "rs", "interlock",
    "toggle", "rtrig", "ftrig",
    "ton", "tof", "tp", "cycle", "sched", "astro", "ramp",
    "hyst", "window", "calib", "smooth", "lut",
    "seq", "ctu", "timeout", "failsafe", "hoa", "hours"
  ]);
  for (const b of config.blocks) {
    if (b.kind !== "rule") continue;
    if (b.join && !fns.has(b.join)) return "„" + b.name + "“ má neznámou funkci.";
    const graph = b.graph && Array.isArray(b.graph.nodes) ? b.graph : null;
    if (graph) {
      if (graph.nodes.length > 24) return "„" + b.name + "“ má příliš mnoho bloků.";
      if ((graph.edges || []).length > 40) return "„" + b.name + "“ má příliš mnoho propojek.";
      const nodeIds = new Set(graph.nodes.map((n) => n.id));
      for (const n of graph.nodes) {
        if (!n || typeof n !== "object") return "„" + b.name + "“ má poškozený blok.";
        // poloha bloku jen jako číslo — text v x/y by se dostal do stylu stránky
        if (n.x != null && !Number.isFinite(Number(n.x))) return "„" + b.name + "“ má poškozenou polohu bloku.";
        if (n.y != null && !Number.isFinite(Number(n.y))) return "„" + b.name + "“ má poškozenou polohu bloku.";
        if (n.x != null) n.x = Number(n.x);
        if (n.y != null) n.y = Number(n.y);
        if (n.kind === "gate" && n.join && !fns.has(n.join)) return "„" + b.name + "“ má neznámou funkci.";
        if (n.kind === "cond") {
          if (n.cardId && !ids.has(n.cardId)) return "„" + b.name + "“ odkazuje na neznámou kartu.";
          if (n.op && !ops.has(n.op)) return "„" + b.name + "“ má neznámou podmínku.";
        }
        if (n.kind === "act") {
          if (!n.cardId) continue;
          if (!ids.has(n.cardId)) return "„" + b.name + "“ odkazuje na neznámou kartu.";
          const target = config.blocks.find((x) => x.id === n.cardId);
          const writable = target && (target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_out" || target.kind === "digital_schedule" || target.kind === "board_rgb" || target.kind === "pixel_strip" || target.kind === "doser" || target.kind === "notify" || target.kind === "buzzer" || isMotionKind(target));
          if (!writable) return "„" + b.name + "“ může nastavit jen světlo, spínač, dávkovač, motor nebo signalní LED.";
          if (n.act && !acts.has(n.act)) return "„" + b.name + "“ má neznámou akci.";
        }
      }
      for (const e of graph.edges || []) {
        if (!nodeIds.has(e.from) || !nodeIds.has(e.to)) return "„" + b.name + "“ má přerušenou propojku.";
      }
      continue;
    }
    const steps = Array.isArray(b.steps) && b.steps.length ? b.steps : [{ when: b.when, then: b.then, else: b.else }];
    if (steps.length > 8) return "„" + b.name + "“ má příliš dlouhý řetěz.";
    if ((b.reset || []).length > 8) return "„" + b.name + "“ má příliš mnoho řádků.";
    for (const step of steps) {
      if ((step.when || []).length > 8 || (step.reset || []).length > 8 || (step.then || []).length > 8 || (step.else || []).length > 8) return "„" + b.name + "“ má příliš mnoho řádků.";
      if (step.join && !fns.has(step.join)) return "„" + b.name + "“ má neznámou funkci.";
    }
    const conds = [...(b.reset || [])];
    const actions = [];
    for (const step of steps) {
      conds.push(...(step.when || []), ...(step.reset || []));
      actions.push(...(step.then || []), ...(step.else || []));
    }
    for (const row of conds) {
      if (row.id && !ids.has(row.id)) return "„" + b.name + "“ odkazuje na neznámou kartu.";
      if (row.op && !ops.has(row.op)) return "„" + b.name + "“ má neznámou podmínku.";
    }
    for (const row of actions) {
      if (!row.id) continue;
      if (!ids.has(row.id)) return "„" + b.name + "“ odkazuje na neznámou kartu.";
      const target = config.blocks.find((x) => x.id === row.id);
      const writable = target && (target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_out" || target.kind === "digital_schedule" || target.kind === "board_rgb" || target.kind === "pixel_strip" || target.kind === "doser" || target.kind === "notify" || target.kind === "buzzer" || isMotionKind(target));
      if (!writable) return "„" + b.name + "“ může nastavit jen světlo, spínač, dávkovač, motor nebo signalní LED.";
      if (row.act && !acts.has(row.act)) return "„" + b.name + "“ má neznámou akci.";
    }
  }
  return "";
}

export function evaluate(config, secondOfDay, simSeconds, memory, opts) {
  const minute = secondOfDay / 60;
  const pwmSim = opts && opts.pwmSim && opts.pwmSim.active ? opts.pwmSim : null;
  const simIds = pwmSim && Array.isArray(pwmSim.ids) ? new Set(pwmSim.ids) : null;
  const simMinute = pwmSim ? clamp(Number(pwmSim.minute) || 0, 0, 1439) : minute;
  const values = {};
  // v3 „co kdyby“: ručně nastavené hodnoty čidel (náhled / simulace)
  const simVals = opts && opts.simValues ? opts.simValues : null;
  for (const b of config.blocks) {
    if (simVals && Object.prototype.hasOwnProperty.call(simVals, b.id) && simVals[b.id] != null) {
      const v = simVals[b.id];
      if (b.kind === "binary_sensor") { values[b.id] = { output: !!v, valid: true, sim: true }; continue; }
      if (b.kind === "temperature" || b.kind === "sensor" || b.kind === "analog_channel") { values[b.id] = { temp: Number(v), valid: true, sim: true }; continue; }
    }
    if (b.kind === "temperature") {
      if (b.source === "sim") values[b.id] = { temp: simTemp(simSeconds) + (Number(b.offset) || 0), valid: true };
      else values[b.id] = { temp: null, valid: false };
    } else if (b.kind === "sensor" || b.kind === "analog_channel") {
      values[b.id] = { temp: null, valid: false };
    } else if (b.kind === "binary_sensor") {
      values[b.id] = { output: false, valid: true };
    } else if (b.kind === "schedule") {
      const dayOk = scheduleWeekdayOn(b.weekdays != null ? b.weekdays : 127);
      const win = dayOk && scheduleOn(b.windows || [], Math.floor(minute));
      values[b.id] = { output: !!win, valid: true };
    }
  }
  const out = {};
  for (const b of config.blocks) {
    if (b.kind === "temperature" || b.kind === "sensor" || b.kind === "analog_channel") {
      out[b.id] = values[b.id];
    } else if (b.kind === "binary_sensor" || b.kind === "schedule") {
      out[b.id] = values[b.id];
    } else if (b.kind === "ads1115" || b.kind === "analog_mux" || b.kind === "i2c_bus" || b.kind === "onewire_bus" || b.kind === "spi_bus") {
      out[b.id] = { ready: true };
    } else if (b.kind === "pwm_group") {
      out[b.id] = { ready: true, mode: pwmGroupMode(b) };
    } else if (b.kind === "board_rgb" || b.kind === "pixel_strip") {  // pásek stejně jako desková LED (jas, efekty, „zhasnout“)
      const c = boardRgbEffective(b, simSeconds);
      const count = Math.round(clamp(Number(b.pixelCount) || 1, 1, 64));
      out[b.id] = {
        r: c.r,
        g: c.g,
        b: c.b,
        brightness: c.brightness,
        hex: rgbToHex(c.r, c.g, c.b),
        manual: true,
        rgbEffect: b.rgbEffect || "solid",
        address: Math.round(clamp(Number(b.pixelIndex) || 0, 0, count - 1)),
        pixelCount: count,
        pixelAll: !!b.rgbAll
      };
    } else if (b.kind === "pwm_curve") {
      const inSim = !!(simIds && simIds.has(b.id));
      const useMinute = inSim ? simMinute : minute;
      const manual = !!b.manual && !inSim;
      const pts = inSim ? b.points : effectiveCurvePoints(config, b);
      let value = clamp(manual ? Number(b.manualValue) || 0 : curveValue(pts, useMinute), 0, 100);
      const eff = pwmMemberAfterGroup(config, b.id, value, manual);
      out[b.id] = { out: eff.out, manual: eff.manual };
    } else if (b.kind === "pwm_map") {
      const src = values[b.input];
      const manual = !!b.manual;
      let value = 0;
      if (manual) value = clamp(Number(b.manualValue) || 0, 0, 100);
      else if (src && src.valid) value = clamp(mapRange(src.temp, b.inMin, b.inMax, b.outMin, b.outMax), 0, 100);
      const eff = pwmMemberAfterGroup(config, b.id, value, manual);
      out[b.id] = {
        out: eff.out,
        manual: eff.manual,
        valid: !!(src && src.valid) || eff.manual,
        temp: src ? src.temp : null
      };
    } else if (b.kind === "digital_out") {
      if (isPulseOut(b)) {
        const until = memory ? Number(memory["pu:" + b.id]) || 0 : 0;
        out[b.id] = { output: until > (Number(simSeconds) || 0), pulse: true };
      } else out[b.id] = { output: !!b.on };
    } else if (b.kind === "digital_schedule") {
      const auto = scheduleOn(b.windows || [], Math.floor(minute), b.weekdays != null ? b.weekdays : 127, new Date());
      out[b.id] = { output: b.manual ? !!b.on : auto, manual: !!b.manual };
    } else if (b.kind === "schedule") {
      const auto = scheduleOn(b.windows || [], Math.floor(minute), b.weekdays, new Date());
      out[b.id] = { output: auto };
    } else if (b.kind === "binary_sensor") {
      out[b.id] = { output: !!b.on, valid: true };
    } else if (b.kind === "analog_channel") {
      out[b.id] = { temp: 0, valid: false };
    } else if (b.kind === "i2c_bus" || b.kind === "onewire_bus" || b.kind === "spi_bus" || b.kind === "ads1115" || b.kind === "analog_mux") {
      out[b.id] = { ready: true };
    } else if (b.kind === "thermostat") {
      const src = values[b.input];
      if (!src || !src.valid) {
        memory[b.id] = false;
        out[b.id] = { output: false, valid: false, temp: null };
      } else {
        const on = thermostatNext(!!memory[b.id], src.temp, b.target, b.hysteresis, b.mode, b.tmin, b.tmax);
        memory[b.id] = on;
        out[b.id] = { output: on, valid: true, temp: src.temp };
      }
    } else if (b.kind === "display") {
      out[b.id] = { ready: true };
    } else if (b.kind === "doser") {
      out[b.id] = { output: false, ml: 0 };
    } else if (b.kind === "notify") {
      out[b.id] = { output: false, valid: true };
    } else if (b.kind === "buzzer") {
      out[b.id] = { output: false, valid: true, buzz: true };
    } else if (isMotionKind(b)) {
      const mm = memory ? (memory["mo:" + b.id] || (memory["mo:" + b.id] = { pos: Number(b.manualValue) || 0, t: simSeconds })) : { pos: Number(b.manualValue) || 0 };
      out[b.id] = { out: mm.pos, output: false, valid: true, target: clamp(Number(b.manualValue) || 0, motionMin(b), 100) };
    } else if (b.kind === "i2c_expander") {
      out[b.id] = { ready: true };
    } else if (b.kind === "rule") {
      out[b.id] = { output: false, valid: false };
    }
  }
  applyRules(config, out, memory, secondOfDay, simSeconds);
  autoOffSim(config, out, memory, simSeconds);
  motionSim(config, out, memory, simSeconds);
  pulseSim(config, out, memory, simSeconds);
  buzzSim(config, out, memory, simSeconds);
  timerSim(config, out, memory, simSeconds);
  return out;
}

/** Běžící časovače (jako blockTimer v engine.cpp): automatizace dostane svůj nejkratší
 *  zbývající, karta, kterou automatizace nastavuje, ten samý (s rule), spínač se samovypnutím
 *  svůj odpočet. timer = { left, total, on, kind, rule? } v sekundách. */
function timerSim(config, out, memory, simSeconds) {
  if (!memory) return;
  const now = Number(simSeconds) || 0;
  const ruleTimers = {};
  for (const key of Object.keys(memory)) {
    const st = memory[key];
    if (!st || typeof st !== "object" || !st.run || !(now - (st.runAt || 0) <= 3)) continue;
    const parts = key.split(":");
    if (parts.length < 3) continue;
    const ruleId = parts[1];
    const left = Math.max(0, st.run.end - now);
    const cur = ruleTimers[ruleId];
    if (cur && cur.left <= left) continue;
    ruleTimers[ruleId] = { left: Math.ceil(left), total: Math.ceil(st.run.total), on: st.run.on, kind: parts[0] };
  }
  for (const b of config.blocks) {
    const lv = out[b.id];
    if (!lv) continue;
    if (b.kind === "rule") {
      if (ruleTimers[b.id]) lv.timer = { ...ruleTimers[b.id] };
      continue;
    }
    if (lv.offIn != null && lv.output) {
      lv.timer = { left: lv.offIn, total: clampAutoOffSec(b.autoOffSec), on: true, kind: "autooff" };
      continue;
    }
    for (const r of config.blocks) {
      if (r.kind !== "rule" || !ruleTimers[r.id]) continue;
      const nodes = (r.graph && r.graph.nodes) || [];
      if (!nodes.some((n) => n.kind === "act" && n.cardId === b.id)) continue;
      const t = ruleTimers[r.id];
      if (lv.timer && lv.timer.left <= t.left) continue;
      lv.timer = { ...t, rule: r.id };
    }
  }
}

/** Náhled bzučáku: jednorázová melodie na náběžné hraně, poplach/trvale dokud automatizace platí. */
function buzzSim(config, out, memory, simSeconds) {
  if (!memory) return;
  const now = Number(simSeconds) || 0;
  for (const b of config.blocks) {
    if (b.kind !== "buzzer") continue;
    const lv = out[b.id] || (out[b.id] = {});
    const req = !!lv.buzzReq;
    delete lv.buzzReq;
    const m = memory["bz:" + b.id] || (memory["bz:" + b.id] = { playing: false, start: 0, held: false, prev: false, testUntil: 0 });
    if (buzzPattern(b).loop) {
      if (req && !m.held) { m.playing = true; m.start = now; }
      m.held = req;
    } else if (req && !m.prev) { m.playing = true; m.start = now; }
    m.prev = req;
    lv.output = buzzSounding(b, m, now);
  }
}

/** Spínač s „vypnout sám po“ (jako engine.cpp): odpočet běží od zapnutí, po něm výstup vypne
 *  a drží vypnuto, dokud „zapni“ (ručně nebo automatizací) nepřijde znovu. offs = kolikrát už vypnul. */
function autoOffSim(config, out, memory, simSeconds) {
  if (!memory) return;
  const now = Number(simSeconds) || 0;
  for (const b of config.blocks) {
    if (b.kind !== "digital_out" || isPulseOut(b)) continue;
    const sec = clampAutoOffSec(b.autoOffSec);
    const lv = out[b.id];
    if (!sec || !lv) continue;
    const m = memory["ao:" + b.id] || (memory["ao:" + b.id] = { prev: false, at: 0, expired: false, offs: 0 });
    const req = !!lv.output;
    if (req && !m.prev) { m.at = now; m.expired = false; }
    if (!req) m.expired = false;
    if (req && !m.expired && now - m.at >= sec) { m.expired = true; m.offs++; }
    m.prev = req;
    if (m.expired) lv.output = false;
    else if (req) lv.offIn = Math.max(0, Math.ceil(sec - (now - m.at)));
    lv.offs = m.offs;
  }
}

/** Náhled impulzu: automatizace drží „zapni“ → cvakne jen jednou na začátku (jako motion.cpp). */
function pulseSim(config, out, memory, simSeconds) {
  if (!memory) return;
  const now = Number(simSeconds) || 0;
  for (const b of config.blocks) {
    if (!isPulseOut(b)) continue;
    const lv = out[b.id] || (out[b.id] = {});
    const req = !!lv.pulseReq;
    delete lv.pulseReq;
    const active = (Number(memory["pu:" + b.id]) || 0) > now;
    if (req && !memory["pr:" + b.id] && !active) memory["pu:" + b.id] = now + clampPulseMs(b.pulseMs) / 1000;
    memory["pr:" + b.id] = req;
    lv.output = (Number(memory["pu:" + b.id]) || 0) > now;
    lv.pulse = true;
  }
}

/** Náhled pohybu: poloha jede k cíli rychlostí prvku (jako motion.cpp). */
function motionSim(config, out, memory, simSeconds) {
  for (const b of config.blocks) {
    if (!isMotionKind(b)) continue;
    const lv = out[b.id];
    if (!lv) continue;
    const mm = memory && memory["mo:" + b.id];
    if (!mm) { lv.out = lv.target; continue; }
    const dt = Math.max(0, Math.min(5, (Number(simSeconds) || 0) - (Number(mm.t) || 0)));
    mm.t = Number(simSeconds) || 0;
    let target = clamp(Number(lv.target) || 0, motionMin(b), 100);
    let pctPerSec = Infinity;
    if (b.kind === "motor") {
      // změna směru: nejdřív na nulu (jako motion.cpp)
      if (mm.pos !== 0 && target !== 0 && (mm.pos > 0) !== (target > 0)) target = 0;
      const ramp = clamp(Number(b.travel ?? 1), 0, 30);
      pctPerSec = ramp > 0.05 ? 100 / ramp : Infinity;
      const diff = target - mm.pos;
      const step = pctPerSec * dt;
      mm.pos = Math.abs(diff) <= step ? target : mm.pos + Math.sign(diff) * step;
      lv.out = Math.round(mm.pos * 10) / 10;
      lv.output = lv.out !== 0;
      continue;
    }
    if (b.kind === "servo") {
      const span = Math.abs((Number(b.angleMax) || 180) - (Number(b.angleMin) || 0));
      if (Number(b.speed) > 0 && span >= 1) pctPerSec = Number(b.speed) / span * 100;
    }
    if (b.kind === "cover") pctPerSec = 100 / clamp(Number(b.travel) || 20, 2, 300);
    if (b.kind === "stepper") pctPerSec = clamp(Number(b.speed) || 800, 10, 10000) / clamp(Number(b.stepCount) || 3200, 10, 1000000) * 100;
    const diff = target - mm.pos;
    const step = pctPerSec * dt;
    mm.pos = Math.abs(diff) <= step ? target : mm.pos + Math.sign(diff) * step;
    lv.out = Math.round(mm.pos * 10) / 10;
    lv.output = Math.abs(target - mm.pos) > 0.05;
  }
}

function ruleFn(rule) {
  const fn = rule && rule.join;
  const ok = [
    "or", "xor", "nand", "nor", "not", "rs", "interlock",
    "toggle", "rtrig", "ftrig",
    "ton", "tof", "tp", "cycle", "sched", "astro", "ramp",
    "hyst", "window", "calib", "smooth", "lut",
    "seq", "ctu", "timeout", "failsafe", "hoa", "hours"
  ];
  if (ok.includes(fn)) return fn;
  return "and";
}

function gateLevel(fn, bits) {
  if (!bits.length) return null;
  if (fn === "not") return bits[0] === null ? null : !bits[0];
  if (fn === "xor") {
    if (bits.length < 2 || bits.some((b) => b === null)) return null;
    return bits.filter(Boolean).length % 2 === 1;
  }
  if (fn === "interlock") {
    if (bits.some((b) => b === null)) return null;
    const on = bits.filter(Boolean).length;
    if (on >= 2) return false;
    return on === 1;
  }
  if (fn === "or" || fn === "nor") {
    const or = combineHits("or", bits);
    if (or === null) return null;
    return fn === "nor" ? !or : or;
  }
  const and = combineHits("and", bits);
  if (and === null) return null;
  return fn === "nand" ? !and : and;
}

function memState(memory, key) {
  if (!memory[key] || typeof memory[key] !== "object") memory[key] = {};
  return memory[key];
}

function evalSmartGate(join, bits, g, rule, memory, nowSec, secondOfDay, config, out) {
  const sec = Math.max(0.05, Number(g.value) > 0 ? Number(g.value) : 5);
  const sec2 = Math.max(0.05, Number(g.value2) > 0 ? Number(g.value2) : sec);
  const key = join + ":" + rule.id + ":" + g.id;
  const st = memState(memory, key);
  const inp = bits.length ? bits[0] : null;
  // běžící časovač (jako engine.cpp): kolik zbývá — ukáže se na kartě i displeji
  st.run = null;
  st.runAt = nowSec;
  const run = (t0, s, on) => { st.run = { end: t0 + s, total: s, on: !!on }; };

  if (join === "toggle") {
    if (inp === null) return null;
    if (st.prev === undefined) st.prev = !!inp;
    if (inp && !st.prev) st.q = !st.q;
    st.prev = !!inp;
    return !!st.q;
  }
  if (join === "rtrig") {
    if (inp === null) return null;
    const rise = inp && !st.prev;
    st.prev = !!inp;
    return rise;
  }
  if (join === "ftrig") {
    if (inp === null) return null;
    const fall = !inp && !!st.prev;
    st.prev = !!inp;
    return fall;
  }
  if (join === "ton") {
    if (inp === null) return null;
    if (!inp) { st.t0 = null; st.q = false; return false; }
    if (st.t0 == null) st.t0 = nowSec;
    st.q = (nowSec - st.t0) >= sec;
    if (!st.q) run(st.t0, sec, false);
    return !!st.q;
  }
  if (join === "tof") {
    if (inp === null) return null;
    if (inp) { st.q = true; st.t0 = null; return true; }
    if (st.q) {
      if (st.t0 == null) st.t0 = nowSec;
      if ((nowSec - st.t0) >= sec) { st.q = false; st.t0 = null; return false; }
      run(st.t0, sec, true);
      return true;
    }
    return false;
  }
  if (join === "tp") {
    if (inp === null) return null;
    if (st.t0 != null) {
      if ((nowSec - st.t0) >= sec) { st.t0 = null; st.q = false; }
      else st.q = true;
    } else if (inp && !st.prev) {
      st.t0 = nowSec;
      st.q = true;
    }
    st.prev = !!inp;
    if (st.t0 != null && st.q) run(st.t0, sec, true);
    return !!st.q;
  }
  if (join === "cycle") {
    if (inp === false) { st.t0 = null; st.phase = 0; return false; }
    if (inp === null && st.t0 == null) return null;
    if (st.t0 == null) { st.t0 = nowSec; st.phase = 1; }
    const span = st.phase ? sec : sec2;
    if ((nowSec - st.t0) >= span) {
      st.t0 = nowSec;
      st.phase = st.phase ? 0 : 1;
    }
    run(st.t0, st.phase ? sec : sec2, !!st.phase);
    return !!st.phase;
  }
  if (join === "sched") {
    const start = Math.max(0, Math.min(1439, Math.round(Number(g.value) || 0)));
    const end = Math.max(0, Math.min(1439, Math.round(Number(g.value2) || 0)));
    const minute = Math.floor((Number(secondOfDay) || 0) / 60) % 1440;
    if (start === end) return true;
    if (start < end) return minute >= start && minute < end;
    return minute >= start || minute < end;
  }
  if (join === "astro") {
    const minute = Math.floor((Number(secondOfDay) || 0) / 60) % 1440;
    const offset = Math.round(Number(g.value) || 0);
    const dawn = (6 * 60 + offset + 1440) % 1440;
    const dusk = (20 * 60 + offset + 1440) % 1440;
    const day = dawn < dusk ? (minute >= dawn && minute < dusk) : (minute >= dawn || minute < dusk);
    return !day;
  }
  if (join === "ramp") {
    if (inp === null) return null;
    if (!inp) { st.t0 = null; return false; }
    if (st.t0 == null) st.t0 = nowSec;
    if ((nowSec - st.t0) < sec) run(st.t0, sec, false);
    return (nowSec - st.t0) >= sec;
  }
  if (join === "window" || join === "hyst") {
    const src = config.blocks.find((b) => b.id === g.cardId);
    const n = blockReading(src, out[g.cardId]);
    if (n == null) { if (join === "hyst") st.q = false; return null; }  // výpadek čidla: jako deska — neplatí
    const lo = Number(g.value);
    const hi = Number(g.value2);
    if (join === "window") {
      const min = Math.min(lo, hi);
      const max = Math.max(lo, hi);
      return n >= min && n <= max;
    }
    const onBelow = lo;
    const offAbove = hi > lo ? hi : lo + 1;
    if (st.q === undefined) st.q = false;
    if (!st.q && n <= onBelow) st.q = true;
    if (st.q && n >= offAbove) st.q = false;
    return !!st.q;
  }
  if (join === "timeout") {
    if (inp === null) return null;
    if (!inp) { st.t0 = null; return false; }
    if (st.t0 == null) st.t0 = nowSec;
    if ((nowSec - st.t0) < sec) run(st.t0, sec, false);
    return (nowSec - st.t0) >= sec;
  }
  if (join === "ctu") {
    if (inp === null) return null;
    if (st.count == null) st.count = 0;
    if (inp && !st.prev) st.count += 1;
    st.prev = !!inp;
    const target = Math.max(1, Math.round(Number(g.value) || 5));
    if (st.count >= target) { st.count = 0; return true; }
    return false;
  }
  if (join === "hours") {
    if (inp === true) {
      if (st.t0 == null) st.t0 = nowSec;
      st.acc = (Number(st.acc) || 0) + Math.max(0, nowSec - (st.last || nowSec));
      st.last = nowSec;
    } else {
      st.t0 = null;
      st.last = nowSec;
    }
    const limitH = Math.max(0.01, Number(g.value) || 100);
    return (Number(st.acc) || 0) >= limitH * 3600;
  }
  if (join === "failsafe" || join === "hoa" || join === "seq" || join === "calib" || join === "smooth" || join === "lut") {
    return gateLevel("and", bits);
  }
  return gateLevel(join, bits);
}

function blockReading(block, live) {
  if (!block || !live) return null;
  if (block.kind === "temperature" || block.kind === "sensor" || block.kind === "analog_channel") {
    if (!live.valid || live.temp == null) return null;
    return Number(live.temp);
  }
  if (isMotionKind(block)) return live.out != null ? Number(live.out) : live.target != null ? Number(live.target) : null;  // poloha / rychlost
  if (block.kind === "board_rgb") {
    const c = scaleBoardRgb(block);
    return (c.r + c.g + c.b) / 3;
  }
  if (block.kind === "pwm_curve" || block.kind === "pwm_map") return Number(live.out) || 0;
  if (block.kind === "rule") {
    if (!live.valid) return null;
    return live.output ? 1 : 0;
  }
  if (block.kind === "digital_out" || block.kind === "digital_schedule" || block.kind === "thermostat" || block.kind === "binary_sensor" || block.kind === "schedule" || block.kind === "notify") {
    return live.output ? 1 : 0;
  }
  return null;
}

/* ---------- Bod 6: text zprávy ---------- */
/** Doplní {nazev} {hodnota} {cas} — stejně jako firmware. */
export function notifyText(block, valueText, timeText) {
  let t = block && block.text ? String(block.text) : "Pozor: {nazev}";
  t = t.split("{nazev}").join(block ? block.name : "");
  t = t.split("{hodnota}").join(valueText || "?");
  t = t.split("{cas}").join(timeText || "");
  return t;
}

function conditionHit(cond, blocks, out) {
  const src = blocks.find((b) => b.id === cond.id);
  if (!src) return null;
  const n = blockReading(src, out[src.id]);
  const op = cond.op || "gt";
  // „lost“ = čidlo nedává platnou hodnotu (odpojené, vadné) — hlídač výpadku
  if (op === "lost") return (n == null) !== !!cond.not;
  if (n == null) return null;
  let hit = false;
  if (op === "on") hit = n > 0;
  else if (op === "off") hit = n <= 0;
  else if (op === "gt") hit = n > Number(cond.value);
  else if (op === "gte") hit = n >= Number(cond.value);
  else if (op === "lt") hit = n < Number(cond.value);
  else if (op === "lte") hit = n <= Number(cond.value);
  else if (op === "eq") hit = Math.abs(n - Number(cond.value)) <= 0.05;
  else return null;
  return cond.not ? !hit : hit;
}

function combineHits(join, bits) {
  if (!bits.length) return null;
  const known = bits.filter((b) => b !== null);
  if (!known.length) return null;
  if (join === "or") {
    if (known.some(Boolean)) return true;
    if (bits.some((b) => b === null)) return null;
    return false;
  }
  if (bits.some((b) => b === null)) return null;
  return known.every(Boolean);
}

function applyRgbAction(act, target, out) {
  const br = clamp(Number(target.brightness != null ? target.brightness : 100), 0, 100) / 100;
  let r = Math.round(clamp(Number(act.r) || 0, 0, 255) * br);
  let g = Math.round(clamp(Number(act.g) || 0, 0, 255) * br);
  let b = Math.round(clamp(Number(act.b) || 0, 0, 255) * br);
  const fx = BOARD_RGB_FX.has(act.rgbEffect) ? act.rgbEffect : "solid";
  if (fx === "off") { r = 0; g = 0; b = 0; }
  const count = Math.round(clamp(Number(target.pixelCount) || 1, 1, 64));
  const address = Math.round(clamp(Number(act.address != null ? act.address : target.pixelIndex) || 0, 0, count - 1));
  const live = out[target.id] || (out[target.id] = {});
  live.r = r;
  live.g = g;
  live.b = b;
  live.hex = rgbToHex(r, g, b);
  live.brightness = Math.round(br * 100);
  live.manual = true;
  live.rgbEffect = fx;
  live.address = address;
  live.pixelCount = count;
  live.pixelAll = !!act.rgbAll;
}

function applyAction(act, blocks, out) {
  const target = blocks.find((b) => b.id === act.id);
  if (!target) return;
  if (target.kind === "board_rgb" || target.kind === "pixel_strip") {  // náhled: i LED pásek
    if (act.act === "own") return;
    applyRgbAction(act, target, out);
    return;
  }
  if (target.kind === "notify") {
    if (act.act === "own") return;
    const lv = out[target.id] || (out[target.id] = {});
    lv.output = act.act === "on" || (act.act === "pwm" && Number(act.value) > 0);
    return;
  }
  if (isMotionKind(target)) {
    const lv = out[target.id] || (out[target.id] = {});
    if (act.act === "pwm") lv.target = clamp(Number(act.value) || 0, motionMin(target), 100);
    else if (act.act === "on") lv.target = 100;
    else if (act.act === "off") lv.target = 0;
    return;
  }
  if (target.kind === "buzzer") {
    const bz = out[target.id] || (out[target.id] = {});
    if (act.act === "off" || (act.act === "pwm" && !(Number(act.value) > 0))) { bz.buzzMute = true; bz.buzzReq = false; }
    else if ((act.act === "on" || (act.act === "pwm" && Number(act.value) > 0)) && !bz.buzzMute) bz.buzzReq = true;
    return;
  }
  const writable = target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_out" || target.kind === "digital_schedule" || target.kind === "doser";
  if (!writable) return;
  if (target.manual && (target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_schedule")) return;
  if (act.act === "own") return;
  const live = out[target.id] || (out[target.id] = {});
  if (isPulseOut(target)) {
    if (act.act === "on" || (act.act === "pwm" && Number(act.value) > 0)) live.pulseReq = true;
    return;
  }
  const dig = target.kind === "digital_out" || target.kind === "digital_schedule";
  if (act.act === "dose" && target.kind === "doser") {
    const ml = Number(act.doseMl != null ? act.doseMl : act.value) || 0;
    live.output = ml > 0;
    live.ml = ml;
    return;
  }
  if ((act.act === "pwm" || act.act === "on" || act.act === "off") && (target.kind === "pwm_curve" || target.kind === "pwm_map")) {
    live.out = act.act === "on" ? 100 : act.act === "off" ? 0 : clamp(act.value, 0, 100);
  } else if (act.act === "pwm" && dig) {
    live.output = Number(act.value) > 0;
  } else if (act.act === "on" || act.act === "off") {
    if (dig) live.output = act.act === "on";
  }
}

function edgeSignal(values, fromId, fromPort) {
  const v = values[fromId];
  if (!v) return null;
  if (fromPort === "yes") return v.yes;
  if (fromPort === "no") return v.no;
  return v.out;
}

function applyRuleGraph(rule, config, out, memory, secondOfDay, nowSec) {
  const nodes = rule.graph.nodes || [];
  const edges = rule.graph.edges || [];
  const byId = Object.fromEntries(nodes.map((n) => [n.id, n]));
  const values = {};
  const t = Number(nowSec) || 0;
  const sod = Number(secondOfDay) || 0;
  const sourceReady = (e) => {
    const src = byId[e.from];
    if (!src) return false;
    if (src.kind === "cond") return true;
    return !!values[e.from];
  };
  for (const n of nodes) {
    if (n.kind !== "cond") continue;
    const hit = conditionHit({ id: n.cardId, op: n.op || "gt", value: n.value, not: !!n.not }, config.blocks, out);
    values[n.id] = { out: hit };
  }
  const gates = nodes.filter((n) => n.kind === "gate");
  const incoming = (nid, port) => edges.filter((e) => e.to === nid && (!port || e.toPort === port || (!e.toPort && port === "in")));
  const timed = new Set(["toggle", "rtrig", "ftrig", "ton", "tof", "tp", "cycle", "sched", "astro", "ramp", "window", "hyst", "timeout", "ctu", "hours", "failsafe", "hoa", "seq", "calib", "smooth", "lut", "interlock"]);
  let guard = gates.length + 3;
  while (guard-- > 0) {
    let progressed = false;
    for (const g of gates) {
      if (values[g.id]) continue;
      const join = ruleFn({ join: g.join || "and" });
      if (join === "rs") {
        const setE = incoming(g.id, "set");
        const resetE = incoming(g.id, "reset");
        if ([...setE, ...resetE].some((e) => !sourceReady(e))) continue;
        const set = gateLevel("and", setE.map((e) => edgeSignal(values, e.from, e.fromPort || "out")));
        const reset = gateLevel("and", resetE.map((e) => edgeSignal(values, e.from, e.fromPort || "out")));
        const key = "rs:" + rule.id + ":" + g.id;
        let q = !!memory[key];
        if (reset === true) q = false;
        else if (set === true) q = true;
        memory[key] = q;
        values[g.id] = { yes: q, no: !q, out: q };
        progressed = true;
        continue;
      }
      const ins = incoming(g.id, "in");
      if (join !== "sched" && join !== "astro" && join !== "window" && join !== "hyst" && ins.some((e) => !sourceReady(e))) continue;
      const bits = ins.map((e) => edgeSignal(values, e.from, e.fromPort || "out"));
      const hit = timed.has(join)
        ? evalSmartGate(join, bits, g, rule, memory, t, sod, config, out)
        : gateLevel(join, bits);
      values[g.id] = hit === null ? { yes: null, no: null, out: null } : { yes: !!hit, no: !hit, out: !!hit };
      progressed = true;
    }
    if (!progressed) break;
  }
  for (const n of nodes) {
    if (n.kind !== "act") continue;
    const ins = edges.filter((e) => e.to === n.id);
    let fire = false;
    let known = false;
    for (const e of ins) {
      const sig = edgeSignal(values, e.from, e.fromPort || "yes");
      if (sig === null || sig === undefined) continue;
      known = true;
      if (sig) fire = true;
    }
    if (fire) applyAction({ id: n.cardId, act: n.act || "on", value: n.value, r: n.r, g: n.g, b: n.b, address: n.address, rgbEffect: n.rgbEffect, rgbBlinkMs: n.rgbBlinkMs, rgbAll: n.rgbAll }, config.blocks, out);
    values[n.id] = { out: known ? fire : null };
  }
  const rootGates = gates.filter((g) => !edges.some((e) => e.to === g.id && byId[e.from] && byId[e.from].kind === "gate"));
  const first = rootGates[0] || gates[0];
  const q = first && values[first.id] ? values[first.id].yes : null;
  out[rule.id] = { output: !!q, valid: q !== null && q !== undefined, _graph: values };
}

function applyRules(config, out, memory, secondOfDay, nowSec) {
  const mem = memory || {};
  const rules = config.blocks.filter((b) => b.kind === "rule").sort((a, b) => (Number(a.order) || 0) - (Number(b.order) || 0));
  for (const rule of rules) {
    if (rule.graph && Array.isArray(rule.graph.nodes) && rule.graph.nodes.length) {
      applyRuleGraph(rule, config, out, mem, secondOfDay, nowSec);
      continue;
    }
    const bits = (rule.when || []).filter((c) => c && c.id).map((c) => conditionHit(c, config.blocks, out));
    const fn = ruleFn(rule);
    let hit;
    if (fn === "rs" && !(Array.isArray(rule.steps) && rule.steps.length)) {
      const set = gateLevel("and", bits);
      const reset = gateLevel("and", (rule.reset || []).filter((c) => c && c.id).map((c) => conditionHit(c, config.blocks, out)));
      const key = "rs:" + rule.id;
      let q = !!mem[key];
      if (reset === true) q = false;
      else if (set === true) q = true;
      mem[key] = q;
      hit = q;
      out[rule.id] = { output: q, valid: true };
    } else {
      const steps = Array.isArray(rule.steps) && rule.steps.length ? rule.steps : [{ when: rule.when, then: rule.then, else: rule.else }];
      hit = null;
      for (const step of steps) {
        const whens = step.when || [];
        const thens = step.then || [];
        const elses = step.else || [];
        const stepFn = ruleFn({ join: step.join || fn });
        if (stepFn === "rs") {
          const set = gateLevel("and", whens.filter((c) => c && c.id).map((c) => conditionHit(c, config.blocks, out)));
          const reset = gateLevel("and", (step.reset || []).filter((c) => c && c.id).map((c) => conditionHit(c, config.blocks, out)));
          const index = steps.indexOf(step);
          const key = "rs:" + rule.id + (index ? ":" + index : "");
          let q = !!mem[key];
          if (reset === true) q = false;
          else if (set === true) q = true;
          mem[key] = q;
          if (hit === null) hit = q;
          for (const act of (q ? step.then : step.else) || []) applyAction(act, config.blocks, out);
          continue;
        }
        const paired = (!step.join || step.join === "and") && whens.length > 1 && whens.length === thens.length && elses.length === 0;
        if (paired) {
          let known = 0;
          let trues = 0;
          whens.forEach((cond, i) => {
            if (!cond || !cond.id) return;
            const bit = conditionHit(cond, config.blocks, out);
            if (bit === null) return;
            known += 1;
            if (bit) {
              trues += 1;
              if (thens[i]) applyAction(thens[i], config.blocks, out);
            } else if (elses[i]) applyAction(elses[i], config.blocks, out);
          });
          const stepHit = known === 0 ? null : trues > 0;
          if (hit === null) hit = stepHit;
          continue;
        }
        const stepBits = whens.filter((c) => c && c.id).map((c) => conditionHit(c, config.blocks, out));
        const stepHit = gateLevel(stepFn, stepBits);
        if (hit === null) hit = stepHit;
        if (stepHit === null) continue;
        for (const act of (stepHit ? step.then : step.else) || []) applyAction(act, config.blocks, out);
      }
      out[rule.id] = { output: !!hit, valid: hit !== null };
      continue;
    }
    for (const act of (hit ? rule.then : rule.else) || []) applyAction(act, config.blocks, out);
  }
}

/* ===================================================================
 * Plugo v3 — BOD 5: AUTOMATIZACE JAKO VĚTA
 * Laik vyplní větu, aplikace z ní postaví bloky (graf), které umí
 * firmware i náhled. Věta se ukládá do rule.ux.sentence, aby šla
 * příště zase upravit jako věta.
 *
 * Druhy vět:
 *  threshold  Když [čidlo] je nad/pod [hodnota], [udělej] [výstup] (nejdéle N min)
 *  range      Když [čidlo] klesne pod [A], zapni [výstup]; vypni až nad [B]   (dir "low")
 *             Když [čidlo] stoupne nad [B], zapni [výstup]; vypni až pod [A]  (dir "high")
 *  state      Když [vstup] je zapnutý/vypnutý, [udělej] [výstup] (a drž ještě N min)
 *  time       Každý den od [čas] do [čas] [udělej] [výstup]
 *  window     Když [čidlo] je mezi/mimo [A] a [B], [udělej] [výstup]
 *  pulse      Když se [vstup] zapne, [udělej] [výstup] na N (impulz pevné délky)
 *  toggle     Každé stisknutí [tlačítka] přepne [výstup]
 *  cycle      [výstup] střídavě N zapnuto / M vypnuto (celý den nebo od–do)
 *  lost       Když [čidlo] přestane měřit (déle než N), [udělej] [výstup]
 * U threshold, range, window a state jde přidat „trvá to aspoň N“ (zpožděné zapnutí,
 * soumrakový spínač bez cvakání) — delaySec, časy jsou v sekundách.
 * =================================================================== */

export const SENTENCE_TYPES = [
  { id: "threshold", name: "Když hodnota přeleze mez", icon: "📈", hint: "Teplota nad 30 °C → pošli zprávu" },
  { id: "range", name: "Udržuj v rozmezí", icon: "🎯", hint: "Pod 24 °C zapni topení, nad 25 °C vypni" },
  { id: "state", name: "Když se něco stane", icon: "🔔", hint: "Pohyb → rozsviť na 2 minuty" },
  { id: "time", name: "Podle hodin", icon: "⏰", hint: "Od 7:00 do 21:00 zapni světlo" },
  { id: "window", name: "Mezi dvěma hodnotami", icon: "↔️", hint: "Hladina mezi 20 a 80 % → zelená kontrolka" },
  { id: "pulse", name: "Impulz", icon: "⚡", hint: "Stisk tlačítka → zvonek na 3 s" },
  { id: "toggle", name: "Přepínač tlačítkem", icon: "🔘", hint: "Každý stisk zapne / vypne světlo" },
  { id: "cycle", name: "Cyklovač", icon: "🔁", hint: "Mlžení 10 s zapnuto, 5 min vypnuto" },
  { id: "lost", name: "Hlídač výpadku čidla", icon: "🛟", hint: "Teploměr přestal měřit → vypni topení" }
];

/** Délka v sekundách → „30 s“, „2 min“, „1,5 h“ (pro věty). */
export function fmtDur(sec) {
  const v = Number(sec) || 0;
  const r = (n) => (Math.round(n * 10) / 10).toString().replace(".", decSep());
  if (v >= 3600 && v % 360 === 0) return r(v / 3600) + " h";
  if (v >= 60 && v % 6 === 0) return r(v / 60) + " min";
  return r(v) + " s";
}

let sentSeq = 0;
function sid(prefix) {
  sentSeq = (sentSeq + 1) % 100000;
  return prefix + Date.now().toString(36).slice(-4) + sentSeq.toString(36);
}

/** Výchozí věta pro daný druh. */
export function defaultSentence(type) {
  const base = { v: 1, type: type || "threshold", src: "", op: "gt", value: 30, value2: 25, dir: "low", state: "on", start: 420, end: 1260, target: "", act: "on", level: 100, holdMin: 0, maxMin: 0, delaySec: 0 };
  if (type === "range") Object.assign(base, { value: 24, value2: 25 });
  if (type === "state") Object.assign(base, { holdMin: 2 });
  if (type === "window") Object.assign(base, { value: 20, value2: 80, dir: "in" });
  if (type === "pulse") Object.assign(base, { pulseSec: 3 });
  if (type === "cycle") Object.assign(base, { onSec: 10, offSec: 300, start: 0, end: 0 });
  if (type === "lost") Object.assign(base, { delaySec: 30, act: "off" });
  return base;
}

/** Převod věty na graf (nodes + edges), který vyhodnocuje engine. */
export function sentenceToGraph(s) {
  const nodes = [];
  const edges = [];
  const edge = (from, fromPort, to, toPort) => edges.push({ id: sid("e"), from, fromPort, to, toPort: toPort || "in" });
  const actNode = (x, y) => {
    const isPwm = s.act === "pwm";
    const n = { id: sid("a"), kind: "act", cardId: s.target || "", act: isPwm ? "pwm" : (s.act === "off" ? "off" : "on"), value: isPwm ? Number(s.level) || 0 : 0, x, y };
    nodes.push(n);
    return n;
  };
  // pojistka „nejdéle N minut“: main → timeout → AND(main, NOT timeout) → akce
  const withMax = (main, port, x, y) => {
    const maxSec = Math.round((Number(s.maxMin) || 0) * 60);
    if (maxSec <= 0) {
      const a = actNode(x + 260, y);
      edge(main.id, port, a.id);
      return;
    }
    const tm = { id: sid("g"), kind: "gate", join: "timeout", value: maxSec, x: x + 240, y: y + 110 };
    const and = { id: sid("g"), kind: "gate", join: "and", x: x + 480, y };
    nodes.push(tm, and);
    edge(main.id, port, tm.id);
    edge(main.id, port, and.id);
    edge(tm.id, "no", and.id);
    const a = actNode(x + 720, y);
    edge(and.id, "yes", a.id);
  };
  // „trvá to aspoň N s“: main → zpožděné zapnutí (ton) → dál; bez zpoždění rovnou dál
  const delaySec = Math.max(0, Math.round(Number(s.delaySec) || 0));
  const withDelay = (main, port, x, y) => {
    if (delaySec <= 0) { withMax(main, port, x, y); return; }
    const d = { id: sid("g"), kind: "gate", join: "ton", value: delaySec, x: x + 240, y: y + 220 };
    nodes.push(d);
    edge(main.id, port, d.id);
    withMax(d, "yes", x + 240, y + 220);
  };
  const secOf = (v, def) => Math.max(1, Math.round(Number(v) > 0 ? Number(v) : def));
  if (s.type === "time") {
    const g = { id: sid("g"), kind: "gate", join: "sched", value: Math.round(Number(s.start) || 0), value2: Math.round(Number(s.end) || 0), x: 300, y: 60 };
    nodes.push(g);
    withMax(g, "yes", 300, 60);
    return { nodes, edges };
  }
  if (s.type === "range") {
    const lo = Math.min(Number(s.value), Number(s.value2));
    const hi = Math.max(Number(s.value), Number(s.value2));
    const g = { id: sid("g"), kind: "gate", join: "hyst", cardId: s.src || "", value: lo, value2: hi, x: 300, y: 60 };
    nodes.push(g);
    withDelay(g, s.dir === "high" ? "no" : "yes", 300, 60);
    return { nodes, edges };
  }
  if (s.type === "window") {
    const lo = Math.min(Number(s.value), Number(s.value2));
    const hi = Math.max(Number(s.value), Number(s.value2));
    const g = { id: sid("g"), kind: "gate", join: "window", cardId: s.src || "", value: lo, value2: hi, x: 300, y: 60 };
    nodes.push(g);
    withDelay(g, s.dir === "out" ? "no" : "yes", 300, 60);
    return { nodes, edges };
  }
  if (s.type === "cycle") {
    const g = { id: sid("g"), kind: "gate", join: "sched", value: Math.round(Number(s.start) || 0), value2: Math.round(Number(s.end) || 0), x: 300, y: 60 };
    const cy = { id: sid("g"), kind: "gate", join: "cycle", value: secOf(s.onSec, 10), value2: secOf(s.offSec, 300), x: 540, y: 60 };
    nodes.push(g, cy);
    edge(g.id, "yes", cy.id);
    withMax(cy, "yes", 540, 60);
    return { nodes, edges };
  }
  if (s.type === "pulse" || s.type === "toggle") {
    const c = { id: sid("c"), kind: "cond", cardId: s.src || "", op: s.state === "off" ? "off" : "on", value: 0, not: false, x: 24, y: 60 };
    const g = s.type === "pulse"
      ? { id: sid("g"), kind: "gate", join: "tp", value: secOf(s.pulseSec, 3), x: 300, y: 60 }
      : { id: sid("g"), kind: "gate", join: "toggle", x: 300, y: 60 };
    nodes.push(c, g);
    edge(c.id, "out", g.id);
    withMax(g, "yes", 300, 60);
    return { nodes, edges };
  }
  if (s.type === "lost") {
    const c = { id: sid("c"), kind: "cond", cardId: s.src || "", op: "lost", value: 0, not: false, x: 24, y: 60 };
    const g = { id: sid("g"), kind: "gate", join: "and", x: 300, y: 60 };
    nodes.push(c, g);
    edge(c.id, "out", g.id);
    withDelay(g, "yes", 300, 60);
    return { nodes, edges };
  }
  if (s.type === "state") {
    const c = { id: sid("c"), kind: "cond", cardId: s.src || "", op: s.state === "off" ? "off" : "on", value: 0, not: false, x: 24, y: 60 };
    nodes.push(c);
    let head = c;
    let port = "out";
    if (delaySec > 0) {
      const d = { id: sid("g"), kind: "gate", join: "ton", value: delaySec, x: 160, y: 200 };
      nodes.push(d);
      edge(c.id, "out", d.id);
      head = d;
      port = "yes";
    }
    const hold = Math.round((Number(s.holdMin) || 0) * 60);
    const g = { id: sid("g"), kind: "gate", join: hold > 0 ? "tof" : "and", value: hold > 0 ? hold : undefined, x: 300, y: 60 };
    nodes.push(g);
    edge(head.id, port, g.id);
    withMax(g, "yes", 300, 60);
    return { nodes, edges };
  }
  // threshold
  const c = { id: sid("c"), kind: "cond", cardId: s.src || "", op: s.op === "lt" ? "lt" : "gt", value: Number(s.value) || 0, not: false, x: 24, y: 60 };
  const g = { id: sid("g"), kind: "gate", join: "and", x: 300, y: 60 };
  nodes.push(c, g);
  edge(c.id, "out", g.id);
  withDelay(g, "yes", 300, 60);
  return { nodes, edges };
}

function fmtNum(n) {
  const v = Number(n);
  if (!Number.isFinite(v)) return "?";
  return (Math.round(v * 10) / 10).toString().replace(".", decSep());
}

/** Lidská věta z věty-dat (pro kartu a náhled). */
export function sentenceText(s, config) {
  if (!s) return "";
  const byId = (id) => (config && config.blocks || []).find((b) => b.id === id);
  const src = byId(s.src);
  const tgt = byId(s.target);
  const srcName = src ? src.name : "(vyber čidlo)";
  const tgtName = tgt ? tgt.name : "(vyber, co ovládat)";
  const unit = src ? unitOf(src) : "";
  const u = unit ? " " + unit : "";
  let doIt;
  if (tgt && tgt.kind === "notify") doIt = "pošli zprávu „" + tgtName + "“";
  else if (isPulseOut(tgt)) doIt = "cvakni " + tgtName;
  else if (tgt && tgt.kind === "buzzer") doIt = "spusť " + tgtName + " (" + buzzPattern(tgt).name.toLowerCase() + ")";
  else if (tgt && tgt.kind === "stepper") doIt = s.act === "off" ? "vrať " + tgtName + " na nulu" : s.act === "on" ? "posuň " + tgtName + " na konec" : "posuň " + tgtName + " na " + fmtNum(s.level) + " %";
  else if (tgt && tgt.kind === "motor") doIt = s.act === "off" || (s.act === "pwm" && !Number(s.level)) ? "zastav " + tgtName : s.act === "on" ? "roztoč " + tgtName + " naplno" : Number(s.level) < 0 ? "roztoč " + tgtName + " dozadu na " + fmtNum(-Number(s.level)) + " %" : "roztoč " + tgtName + " dopředu na " + fmtNum(s.level) + " %";
  else if (tgt && tgt.kind === "cover") doIt = s.act === "off" ? "zavři " + tgtName : s.act === "pwm" ? "nastav " + tgtName + " na " + fmtNum(s.level) + " %" : "otevři " + tgtName;
  else if (tgt && tgt.kind === "servo") doIt = "natoč " + tgtName + " na " + fmtNum(Math.round(servoAngle(tgt, s.act === "off" ? 0 : s.act === "on" ? 100 : s.level))) + "°";
  else if (s.act === "off") doIt = "vypni " + tgtName;
  else if (s.act === "pwm") doIt = "nastav " + tgtName + " na " + fmtNum(s.level) + " %";
  else doIt = "zapni " + tgtName;
  const maxPart = Number(s.maxMin) > 0 ? ", ale nejdéle na " + fmtNum(s.maxMin) + " min" : "";
  const lastsPart = Number(s.delaySec) > 0 ? " a trvá to aspoň " + fmtDur(s.delaySec) : "";
  if (s.type === "time") return "Každý den od " + hhmm(s.start) + " do " + hhmm(s.end) + " " + doIt + maxPart + ".";
  if (s.type === "range") {
    const lo = Math.min(Number(s.value), Number(s.value2));
    const hi = Math.max(Number(s.value), Number(s.value2));
    if (s.dir === "high") return "Když " + srcName + " stoupne nad " + fmtNum(hi) + u + lastsPart + ", " + doIt + maxPart + ". Přestaň, až klesne pod " + fmtNum(lo) + u + ".";
    return "Když " + srcName + " klesne pod " + fmtNum(lo) + u + lastsPart + ", " + doIt + maxPart + ". Přestaň, až stoupne nad " + fmtNum(hi) + u + ".";
  }
  if (s.type === "window") {
    const lo = Math.min(Number(s.value), Number(s.value2));
    const hi = Math.max(Number(s.value), Number(s.value2));
    return "Když " + srcName + " je " + (s.dir === "out" ? "mimo rozmezí " : "mezi ") + fmtNum(lo) + " a " + fmtNum(hi) + u + lastsPart + ", " + doIt + maxPart + ".";
  }
  if (s.type === "cycle") {
    const when = Number(s.start) === Number(s.end) ? "Pořád dokola" : "Každý den od " + hhmm(s.start) + " do " + hhmm(s.end);
    return when + ": " + doIt + " na " + fmtDur(s.onSec) + ", pak " + fmtDur(s.offSec) + " pauza" + maxPart + ".";
  }
  if (s.type === "lost") return "Když " + srcName + " přestane měřit (déle než " + fmtDur(s.delaySec || 1) + "), " + doIt + ".";
  if (s.type === "pulse" || s.type === "toggle") {
    let what = s.state === "off" ? "se vypne" : "se zapne";
    if (src && src.kind === "binary_sensor") {
      const k = BINARY_KINDS[src.source] || BINARY_KINDS.generic;
      what = "ohlásí „" + (s.state === "off" ? k.off : k.on) + "“";
    }
    if (s.type === "toggle") {
      const t = tgt ? tgt.name : "(vyber, co ovládat)";
      return "Pokaždé, když " + srcName + " " + what + ", přepni " + t + " (zapnuto ↔ vypnuto).";
    }
    return "Když " + srcName + " " + what + ", " + doIt + " na " + fmtDur(s.pulseSec) + " (impulz)" + maxPart + ".";
  }
  if (s.type === "state") {
    let what = s.state === "off" ? "je vypnuto" : "je zapnuto";
    if (src && src.kind === "binary_sensor") {
      const k = BINARY_KINDS[src.source] || BINARY_KINDS.generic;
      what = "hlásí „" + (s.state === "off" ? k.off : k.on) + "“";
    }
    const hold = Number(s.holdMin) > 0 ? " a nech to ještě " + fmtNum(s.holdMin) + " min" : "";
    return "Když " + srcName + " " + what + lastsPart + ", " + doIt + hold + maxPart + ".";
  }
  return "Když " + srcName + " je " + (s.op === "lt" ? "pod " : "nad ") + fmtNum(s.value) + u + lastsPart + ", " + doIt + maxPart + ".";
}

/** Je věta úplná (má čidlo i cíl)? Vrací "" nebo lidskou chybu. */
export function sentenceProblem(s, config) {
  if (!s) return "Chybí věta.";
  const ids = new Set((config && config.blocks || []).map((b) => b.id));
  if (s.type !== "time" && s.type !== "cycle" && !ids.has(s.src)) return "Vyber, co se má hlídat.";
  if (!ids.has(s.target)) return "Vyber, co se má stát.";
  if (s.type === "time" && Number(s.start) === Number(s.end)) return "Začátek a konec nesmí být stejný.";
  if ((s.type === "range" || s.type === "window") && Number(s.value) === Number(s.value2)) return "Spodní a horní hranice musí být různé.";
  if (s.type === "cycle" && !(Number(s.onSec) >= 1 && Number(s.offSec) >= 1)) return "Zapnutí i pauza musí trvat aspoň 1 s.";
  if (s.type === "pulse" && !(Number(s.pulseSec) >= 1)) return "Impulz musí trvat aspoň 1 s.";
  return "";
}

/** Krátký otisk grafu bez poloh bloků — pozná, jestli se v blocích něco změnilo
 *  (posunutí bloku na tabuli se nepočítá). */
export function graphSig(graph) {
  const g = graph || {};
  const nodes = (g.nodes || []).map((n) => { const c = Object.assign({}, n); delete c.x; delete c.y; return c; });
  const txt = JSON.stringify([nodes, g.edges || []]);
  let h = 2166136261;
  for (let i = 0; i < txt.length; i++) { h ^= txt.charCodeAt(i); h = Math.imul(h, 16777619); }
  return (h >>> 0).toString(36);
}

/** Věta → bloky: věta se uschová, aby šlo „Zpět na větu“. */
export function sentenceToBlocks(rule) {
  const s = rule && rule.ux && rule.ux.sentence;
  if (!s) return false;
  rule.ux = Object.assign({}, rule.ux, { sentenceBak: s, graphSig: graphSig(rule.graph) });
  delete rule.ux.sentence;
  return true;
}

/** Bloky → zpět na větu. Vrací "same" (bloky neupravené), "changed" (úpravy se zahodí) nebo "" (nejde). */
export function blocksBackState(rule) {
  const ux = rule && rule.ux;
  if (!ux || !ux.sentenceBak) return "";
  return graphSig(rule.graph) === ux.graphSig ? "same" : "changed";
}
export function blocksToSentence(rule) {
  const ux = rule && rule.ux;
  if (!ux || !ux.sentenceBak) return false;
  const s = ux.sentenceBak;
  delete ux.sentenceBak;
  delete ux.graphSig;
  applySentence(rule, s);
  return true;
}

/** Vytvoří / přepíše automatizaci z věty. */
export function applySentence(rule, s) {
  rule.ux = Object.assign({}, rule.ux || {}, { sentence: JSON.parse(JSON.stringify(s)) });
  delete rule.ux.sentenceBak;
  delete rule.ux.graphSig;
  rule.graph = sentenceToGraph(s);
  // starší pole nechat prázdná, ať se nepletou s grafem
  rule.join = "and";
  rule.when = [];
  rule.reset = [];
  rule.then = [];
  rule.else = [];
  rule.steps = [];
  return rule;
}

/* ===================================================================
 * Plugo v3 — BOD 1: RECEPTY „CO CHCEŠ UDĚLAT?“
 * Recept = hotové řešení. Zeptá se jen na lidské věci („jaká teplota
 * je moc?“), pak přidá čidla, výstupy i automatizace najednou.
 *
 * need:  { ref, preset, patch }       — co přidat (ref = jméno pro věty)
 *        reuse: true → když už stejné čidlo v návrhu je, použije se
 * rules: [{ name, sentence }]         — src/target jsou ref z need
 * ask:   otázky; když: (a) => bool    — podmíněné části
 * =================================================================== */

export const RECIPES = [
  {
    id: "aquarium", icon: "🐠", title: "Hlídat teplotu v akváriu",
    text: "Teploměr ve vodě drží topení na zvolené teplotě a když je voda moc teplá, pošle ti zprávu.",
    ask: [
      { key: "target", label: "Jakou teplotu chceš ve vodě držet?", type: "number", unit: "°C", def: 25, min: 15, max: 32, step: 0.5, help: "Pro většinu tropických rybek 24–26 °C." },
      { key: "alarm", label: "Při jaké teplotě tě varovat?", type: "number", unit: "°C", def: 30, min: 20, max: 40, step: 0.5 },
      { key: "notify", label: "Posílat zprávu na mobil?", type: "bool", def: true }
    ],
    plan: (a) => ({
      need: [
        { ref: "temp", preset: "ds-temp", patch: { name: "Teplota vody", place: "aquarium" } },
        { ref: "heat", preset: "switch", patch: { name: "Topení" } },
        a.notify && { ref: "msg", preset: "notify", reuse: true, patch: { name: "Akvárium", text: "Voda má {hodnota}!" }, link: "temp" }
      ],
      rules: [
        { name: "Topení akvária", sentence: { type: "range", dir: "low", src: "temp", value: a.target - 0.3, value2: a.target + 0.3, target: "heat", act: "on" } },
        a.notify && { name: "Akvárium je moc teplé", sentence: { type: "threshold", src: "temp", op: "gt", value: a.alarm, target: "msg", act: "on" } }
      ]
    })
  },
  {
    id: "watering", icon: "🌱", title: "Zalévat květinu",
    text: "Čidlo v hlíně pozná sucho a pustí čerpadlo. Pojistka hlídá, aby čerpadlo nikdy neběželo moc dlouho.",
    ask: [
      { key: "dry", label: "Pod kolik % vlhkosti zalít?", type: "number", unit: "%", def: 30, min: 5, max: 80, step: 1, help: "Většině pokojovek stačí zalít pod 30 %." },
      { key: "wet", label: "Do kolika % zalévat?", type: "number", unit: "%", def: 55, min: 10, max: 95, step: 1 },
      { key: "max", label: "Nejdéle kolik minut může čerpadlo běžet?", type: "number", unit: "min", def: 1, min: 0.2, max: 30, step: 0.1, help: "Pojistka: kdyby čidlo vypadlo z hlíny, čerpadlo nevyteče celou nádrž." },
      { key: "notify", label: "Dát vědět, když se zalévalo?", type: "bool", def: false }
    ],
    plan: (a) => ({
      need: [
        { ref: "soil", preset: "soil", patch: { name: "Vlhkost hlíny" } },
        { ref: "pump", preset: "switch", patch: { name: "Čerpadlo" } },
        a.notify && { ref: "msg", preset: "notify", reuse: true, patch: { name: "Květina", text: "Zalévám, hlína měla {hodnota}." }, link: "soil" }
      ],
      rules: [
        { name: "Zalévání", sentence: { type: "range", dir: "low", src: "soil", value: a.dry, value2: a.wet, target: "pump", act: "on", maxMin: a.max } },
        a.notify && { name: "Zpráva o zalití", sentence: { type: "threshold", src: "soil", op: "lt", value: a.dry, target: "msg", act: "on" } }
      ]
    })
  },
  {
    id: "motion", icon: "💡", title: "Rozsvítit při pohybu",
    text: "Pohybové čidlo rozsvítí světlo a po chvíli klidu ho samo zhasne.",
    ask: [
      { key: "hold", label: "Jak dlouho nechat svítit po posledním pohybu?", type: "number", unit: "min", def: 2, min: 0.1, max: 120, step: 0.5 }
    ],
    plan: (a) => ({
      need: [
        { ref: "pir", preset: "pir", patch: { name: "Pohyb" } },
        { ref: "light", preset: "switch", patch: { name: "Světlo" } }
      ],
      rules: [{ name: "Světlo při pohybu", sentence: { type: "state", src: "pir", state: "on", holdMin: a.hold, target: "light", act: "on" } }]
    })
  },
  {
    id: "leak", icon: "💧", title: "Upozornit na únik vody",
    text: "Destička na podlaze pozná vodu a hned ti pošle zprávu — pod pračku, bojler, do sklepa.",
    ask: [],
    plan: () => ({
      need: [
        { ref: "leak", preset: "leak", patch: { name: "Únik vody" } },
        { ref: "msg", preset: "notify", reuse: true, patch: { name: "Únik vody!", text: "Na podlaze je voda! ({cas})" } }
      ],
      rules: [{ name: "Hlídání vody", sentence: { type: "state", src: "leak", state: "on", target: "msg", act: "on" } }]
    })
  },
  {
    id: "co2", icon: "🌬️", title: "Hlídat vzduch (CO₂)",
    text: "Změří CO₂ a řekne ti, kdy vyvětrat. Volitelně sám zapne větrák.",
    ask: [
      { key: "alarm", label: "Od kolika ppm tě upozornit?", type: "number", unit: "ppm", def: 1200, min: 600, max: 5000, step: 50, help: "Venku je ~420 ppm. Nad 1000 ppm se hůř soustředí, nad 1500 bolí hlava." },
      { key: "fan", label: "Mám zapínat větrák?", type: "bool", def: false }
    ],
    plan: (a) => ({
      need: [
        { ref: "co2", preset: "scd40-co2", reuse: true, patch: { name: "CO₂" } },
        { ref: "msg", preset: "notify", reuse: true, patch: { name: "Vyvětrej", text: "CO₂ je {hodnota} — otevři okno." }, link: "co2" },
        a.fan && { ref: "fan", preset: "switch", patch: { name: "Větrák" } }
      ],
      rules: [
        { name: "Upozornění na CO₂", sentence: { type: "threshold", src: "co2", op: "gt", value: a.alarm, target: "msg", act: "on" } },
        a.fan && { name: "Větrák podle CO₂", sentence: { type: "range", dir: "high", src: "co2", value: Math.max(500, a.alarm - 400), value2: a.alarm - 200, target: "fan", act: "on" } }
      ]
    })
  },
  {
    id: "room", icon: "🌡️", title: "Teplota a vlhkost v místnosti",
    text: "Malá meteostanice: teplota, vlhkost a tlak. Barevně ukáže, jestli je to v pořádku.",
    ask: [
      { key: "notify", label: "Varovat před vlhkem (plísní)?", type: "bool", def: false },
      { key: "hum", label: "Od kolika % vlhkosti varovat?", type: "number", unit: "%", def: 70, min: 40, max: 95, step: 1, when: (a) => a.notify }
    ],
    plan: (a) => ({
      need: [
        { ref: "t", preset: "bme280-temp", reuse: true, patch: { name: "Teplota", place: "room" } },
        { ref: "h", preset: "bme280-hum", reuse: true, patch: { name: "Vlhkost", place: "room" } },
        { ref: "p", preset: "bme280-press", reuse: true, patch: { name: "Tlak vzduchu" } },
        a.notify && { ref: "msg", preset: "notify", reuse: true, patch: { name: "Vlhko v místnosti", text: "Vlhkost je {hodnota} — vyvětrej." }, link: "h" }
      ],
      rules: [a.notify && { name: "Hlídání vlhkosti", sentence: { type: "threshold", src: "h", op: "gt", value: a.hum, target: "msg", act: "on" } }]
    })
  },
  {
    id: "timer", icon: "⏰", title: "Zapínat podle hodin",
    text: "Zásuvka, světlo nebo čerpadlo se samo zapne a vypne v nastavený čas. Každý den.",
    ask: [
      { key: "name", label: "Co budeš zapínat?", type: "text", def: "Světlo" },
      { key: "start", label: "Zapnout v", type: "time", def: 420 },
      { key: "end", label: "Vypnout v", type: "time", def: 1260 }
    ],
    plan: (a) => ({
      need: [{ ref: "out", preset: "switch", patch: { name: a.name || "Zásuvka" } }],
      rules: [{ name: "Plán: " + (a.name || "zásuvka"), sentence: { type: "time", start: a.start, end: a.end, target: "out", act: "on" } }]
    })
  },
  {
    id: "fan", icon: "🔥", title: "Větrák podle teploty",
    text: "Když je moc teplo, zapne větrák (nebo chlazení). Když se ochladí, vypne ho.",
    ask: [
      { key: "on", label: "Od kolika °C větrat?", type: "number", unit: "°C", def: 28, min: 10, max: 60, step: 0.5 },
      { key: "off", label: "Pod kolik °C vypnout?", type: "number", unit: "°C", def: 26, min: 5, max: 59, step: 0.5 }
    ],
    plan: (a) => ({
      need: [
        { ref: "temp", preset: "dht22-temp", reuse: true, patch: { name: "Teplota" } },
        { ref: "fan", preset: "switch", patch: { name: "Větrák" } }
      ],
      rules: [{ name: "Větrání", sentence: { type: "range", dir: "high", src: "temp", value: a.off, value2: a.on, target: "fan", act: "on" } }]
    })
  },
  {
    id: "door", icon: "🚪", title: "Hlídat dveře nebo okno",
    text: "Magnetický kontakt pozná otevření a pošle ti zprávu.",
    ask: [],
    plan: () => ({
      need: [
        { ref: "door", preset: "door", patch: { name: "Dveře" } },
        { ref: "msg", preset: "notify", reuse: true, patch: { name: "Dveře", text: "Dveře se otevřely ({cas})." } }
      ],
      rules: [{ name: "Hlídání dveří", sentence: { type: "state", src: "door", state: "on", target: "msg", act: "on" } }]
    })
  },
  {
    id: "frost", icon: "🥶", title: "Varování před mrazem",
    text: "Teploměr venku nebo ve skleníku. Když hrozí mráz, přijde zpráva — stihneš přikrýt rostliny.",
    ask: [{ key: "limit", label: "Pod kolik °C varovat?", type: "number", unit: "°C", def: 2, min: -20, max: 15, step: 0.5 }],
    plan: (a) => ({
      need: [
        { ref: "temp", preset: "ds-temp", patch: { name: "Teplota venku", place: "outdoor" } },
        { ref: "msg", preset: "notify", reuse: true, patch: { name: "Mráz", text: "Venku je {hodnota} — hrozí mráz!" }, link: "temp" }
      ],
      rules: [{ name: "Hlídání mrazu", sentence: { type: "threshold", src: "temp", op: "lt", value: a.limit, target: "msg", act: "on" } }]
    })
  },
  {
    id: "stock", icon: "⚖️", title: "Hlídat zásobu na váze",
    text: "Váha pod krmivem, peletami nebo kanystrem. Když dochází, pošle zprávu.",
    ask: [{ key: "limit", label: "Pod kolik gramů upozornit?", type: "number", unit: "g", def: 500, min: 1, max: 100000, step: 10 }],
    plan: (a) => ({
      need: [
        { ref: "w", preset: "hx711", patch: { name: "Zásoba" } },
        { ref: "msg", preset: "notify", reuse: true, patch: { name: "Dochází zásoba", text: "Zbývá jen {hodnota}." }, link: "w" }
      ],
      rules: [{ name: "Hlídání zásoby", sentence: { type: "threshold", src: "w", op: "lt", value: a.limit, target: "msg", act: "on" } }]
    })
  },
  {
    id: "tank", icon: "🚰", title: "Hlídat vodu v nádrži",
    text: "Plovák v nádrži nebo sudu. Když voda dochází, dá vědět.",
    ask: [],
    plan: () => ({
      need: [
        { ref: "fl", preset: "float", patch: { name: "Hladina" } },
        { ref: "msg", preset: "notify", reuse: true, patch: { name: "Nádrž", text: "V nádrži dochází voda." } }
      ],
      rules: [{ name: "Hlídání nádrže", sentence: { type: "state", src: "fl", state: "off", target: "msg", act: "on" } }]
    })
  }
];

/** Výchozí odpovědi receptu. */
export function recipeDefaults(recipe) {
  const a = {};
  for (const q of recipe.ask || []) a[q.key] = q.def;
  return a;
}

/** Plán receptu bez prázdných (podmíněných) položek. */
export function recipePlan(recipe, answers) {
  const a = Object.assign(recipeDefaults(recipe), answers || {});
  for (const q of recipe.ask || []) if (q.type === "number") a[q.key] = Number(a[q.key]);
  const p = recipe.plan(a);
  return { need: (p.need || []).filter(Boolean), rules: (p.rules || []).filter(Boolean), answers: a };
}

/** Lidský popis, co recept přidá — ukazuje se před potvrzením. */
export function recipeSummary(recipe, answers) {
  const p = recipePlan(recipe, answers);
  const items = p.need.map((n) => {
    const pr = PRESETS.find((x) => x.id === n.preset);
    return (n.patch && n.patch.name) || (pr ? pr.name : n.preset);
  });
  return { items, rules: p.rules.map((r) => r.name) };
}

/* ---------- přidělování pinů (stejná pravidla jako průvodce) ---------- */
function usedPins(config, exceptId) {
  const used = new Set();
  for (const b of config.blocks) {
    if (b.id === exceptId) continue;
    const role = pinRole(b);
    if (role === "none") continue;
    if (Number(b.pin) >= 0) used.add(Number(b.pin));
    if ((role === "i2c" || role === "dual") && Number(b.pin2) >= 0) used.add(Number(b.pin2));
    for (const p of extraPins(b)) used.add(p);
  }
  return used;
}
/** Najde piny pro nový blok. Vrací "" nebo lidskou chybu. */
export function assignPins(config, block) {
  const role = pinRole(block);
  if (role === "none") { block.pin = -1; return ""; }
  const used = usedPins(config, block.id);
  if (role === "i2c") {
    const bus = config.blocks.find((b) => b.id !== block.id && pinRole(b) === "i2c" && USABLE.includes(Number(b.pin)) && USABLE.includes(Number(b.pin2)));
    if (bus) { block.pin = Number(bus.pin); block.pin2 = Number(bus.pin2); return ""; }
    for (const b of config.blocks) if (b.id !== block.id && pinRole(b) === "i2c") { used.delete(Number(b.pin)); used.delete(Number(b.pin2)); }
    const pref = [currentBoard().i2c, ...USABLE.map((p, i) => [p, USABLE[i + 1]])];
    for (const [a, b] of pref) {
      if (a == null || b == null || used.has(a) || used.has(b)) continue;
      block.pin = a; block.pin2 = b; return "";
    }
    return "Nezbývají dva volné piny pro I²C.";
  }
  const spec = sensorSpec(block);
  const analog = spec && spec.bus === "analog";
  const pool = analog ? currentBoard().analog.filter((p) => USABLE.includes(p)) : USABLE.filter((p) => !pinInputOnly(p) || pinMayBeInputOnly(block, 1));
  const dhtShare = role === "dht" ? config.blocks.find((b) => b.id !== block.id && b.kind === "sensor" && b.source === block.source && pinRole(b) === "dht") : null;
  if (dhtShare) { block.pin = Number(dhtShare.pin); return ""; }
  const prefer = Number(block.pin);
  const first = pool.includes(prefer) && !used.has(prefer) ? prefer : pool.find((p) => !used.has(p));
  if (first == null) return analog ? "Nezbývá volný analogový pin (" + analogPinsText() + ")." : "Nezbývá volný pin.";
  block.pin = first;
  if (role === "dual") {
    used.add(first);
    const p2pref = Number(block.pin2);
    const ok2 = (p) => !used.has(p) && (!pinInputOnly(p) || pinMayBeInputOnly(block, 2));
    const second = USABLE.includes(p2pref) && ok2(p2pref) ? p2pref : USABLE.find(ok2);
    if (second == null) return "Nezbývá druhý volný pin.";
    block.pin2 = second;
  }
  return "";
}

let recipeSeq = 0;
function recipeId() {
  recipeSeq = (recipeSeq + 1) % 1000;
  return "r" + Date.now().toString(36).slice(-6) + recipeSeq.toString(36);
}

/** Je v návrhu už stejné čidlo (pro reuse)? */
function findReusable(config, preset) {
  const b = preset.block;
  return config.blocks.find((x) => x.kind === b.kind && (x.source || "") === (b.source || "") && (x.metric || "") === (b.metric || ""));
}

/**
 * Použije recept na návrh. Mění config; při chybě vše vrátí zpět.
 * Vrací { error, added: [id], rules: [id], reused: [id] }.
 */
export function applyRecipe(config, recipe, answers, newId) {
  const mkId = newId || recipeId;
  const before = JSON.stringify(config.blocks);
  const plan = recipePlan(recipe, answers);
  const refs = Object.create(null);
  const added = [];
  const reused = [];
  const fail = (error) => { config.blocks = JSON.parse(before); return { error, added: [], rules: [], reused: [] }; };
  let order = config.blocks.reduce((m, b) => Math.max(m, Number(b.order) || 0), 0);
  for (const n of plan.need) {
    const preset = PRESETS.find((p) => p.id === n.preset);
    if (!preset) return fail("Recept zná neznámou předvolbu " + n.preset + ".");
    const existing = n.reuse ? findReusable(config, preset) : null;
    if (existing) {
      refs[n.ref] = existing.id;
      reused.push(existing.id);
      continue;
    }
    const block = Object.assign(JSON.parse(JSON.stringify(preset.block)), n.patch || {});
    block.id = mkId();
    block.pinned = true;
    block.order = ++order;
    const err = assignPins(config, block);
    if (err) return fail(err);
    config.blocks.push(block);
    refs[n.ref] = block.id;
    added.push(block.id);
  }
  // zpráva si vezme hodnotu z odkazovaného čidla
  for (const n of plan.need) {
    if (!n.link) continue;
    const b = config.blocks.find((x) => x.id === refs[n.ref]);
    if (b && b.kind === "notify" && !b.input) b.input = refs[n.link] || "";
  }
  const rules = [];
  for (const r of plan.rules) {
    const s = Object.assign(defaultSentence(r.sentence.type), { holdMin: 0 }, r.sentence);
    if (s.src) s.src = refs[s.src] || s.src;
    if (s.target) s.target = refs[s.target] || s.target;
    const rule = { id: mkId(), kind: "rule", name: r.name, appearance: "veta", pin: -1, pinned: true, order: ++order };
    applySentence(rule, s);
    config.blocks.push(rule);
    rules.push(rule.id);
  }
  if (config.blocks.length > 32) return fail("Návrh by měl víc než 32 prvků — něco nejdřív odeber.");
  const err = validate(config);
  if (err) return fail(err);
  return { error: "", added, rules, reused };
}

/* ===================================================================
 * Plugo v3 — BOD 10: QR kód (bez knihoven)
 * Bajtový režim, oprava chyb M (~15 %), verze 1–10 (do 213 bajtů).
 * =================================================================== */
const QR_M = [null,
  [10, 1, 16, 0, 0], [16, 1, 28, 0, 0], [26, 1, 44, 0, 0], [18, 2, 32, 0, 0], [24, 2, 43, 0, 0],
  [16, 4, 27, 0, 0], [18, 4, 31, 0, 0], [22, 2, 38, 2, 39], [22, 3, 36, 2, 37], [26, 4, 43, 1, 44]];
const QR_ALIGN = [null, [], [6, 18], [6, 22], [6, 26], [6, 30], [6, 34], [6, 22, 38], [6, 24, 42], [6, 26, 46], [6, 28, 50]];
function qrMul(x, y) {
  let z = 0;
  for (let i = 7; i >= 0; i--) {
    z = (z << 1) ^ ((z >>> 7) * 0x11d);
    z ^= ((y >>> i) & 1) * x;
  }
  return z & 0xff;
}
function qrDivisor(degree) {
  const r = new Array(degree).fill(0);
  r[degree - 1] = 1;
  let root = 1;
  for (let i = 0; i < degree; i++) {
    for (let j = 0; j < r.length; j++) {
      r[j] = qrMul(r[j], root);
      if (j + 1 < r.length) r[j] ^= r[j + 1];
    }
    root = qrMul(root, 2);
  }
  return r;
}
function qrRemainder(data, div) {
  const res = div.map(() => 0);
  for (const b of data) {
    const f = b ^ res.shift();
    res.push(0);
    div.forEach((c, i) => { res[i] ^= qrMul(c, f); });
  }
  return res;
}
function utf8Bytes(text) {
  if (typeof TextEncoder !== "undefined") return Array.from(new TextEncoder().encode(text));
  return Array.from(unescape(encodeURIComponent(text)), (c) => c.charCodeAt(0));
}
/**
 * Vrátí { size, mods } (mods[y][x] = true je černý čtverec) nebo null, když je text moc dlouhý.
 * forceMask (0–7) jen pro testy.
 */
export function qrMatrix(text, forceMask) {
  const bytes = utf8Bytes(String(text));
  let ver = 0;
  for (let v = 1; v <= 10; v++) {
    const [, b1, d1, b2, d2] = QR_M[v];
    const cap = b1 * d1 + b2 * d2;
    const bits = 4 + (v < 10 ? 8 : 16) + bytes.length * 8;
    if (bits <= cap * 8) { ver = v; break; }
  }
  if (!ver) return null;
  const [ecLen, b1, d1, b2, d2] = QR_M[ver];
  const capBytes = b1 * d1 + b2 * d2;
  // data bity
  const bits = [];
  const put = (val, len) => { for (let i = len - 1; i >= 0; i--) bits.push((val >>> i) & 1); };
  put(4, 4);
  put(bytes.length, ver < 10 ? 8 : 16);
  bytes.forEach((b) => put(b, 8));
  put(0, Math.min(4, capBytes * 8 - bits.length));
  put(0, (8 - (bits.length % 8)) % 8);
  const data = [];
  for (let i = 0; i < bits.length; i += 8) data.push(parseInt(bits.slice(i, i + 8).join(""), 2));
  for (let pad = 0xec; data.length < capBytes; pad ^= 0xec ^ 0x11) data.push(pad);
  // bloky + oprava chyb + prokládání
  const div = qrDivisor(ecLen);
  const blocks = [];
  let k = 0;
  for (let i = 0; i < b1 + b2; i++) {
    const len = i < b1 ? d1 : d2;
    const dat = data.slice(k, k + len);
    k += len;
    blocks.push({ dat, ec: qrRemainder(dat, div) });
  }
  const code = [];
  const maxD = Math.max(d1, d2);
  for (let i = 0; i < maxD; i++) for (const b of blocks) if (i < b.dat.length) code.push(b.dat[i]);
  for (let i = 0; i < ecLen; i++) for (const b of blocks) code.push(b.ec[i]);
  // matice
  const size = ver * 4 + 17;
  const mods = Array.from({ length: size }, () => new Array(size).fill(false));
  const fn = Array.from({ length: size }, () => new Array(size).fill(false));
  const set = (x, y, dark) => { mods[y][x] = !!dark; fn[y][x] = true; };
  for (let i = 0; i < size; i++) { set(6, i, i % 2 === 0); set(i, 6, i % 2 === 0); }
  const finder = (cx, cy) => {
    for (let dy = -4; dy <= 4; dy++) for (let dx = -4; dx <= 4; dx++) {
      const d = Math.max(Math.abs(dx), Math.abs(dy));
      const x = cx + dx;
      const y = cy + dy;
      if (x >= 0 && x < size && y >= 0 && y < size) set(x, y, d !== 2 && d !== 4);
    }
  };
  finder(3, 3); finder(size - 4, 3); finder(3, size - 4);
  const al = QR_ALIGN[ver];
  const n = al.length;
  for (let i = 0; i < n; i++) for (let j = 0; j < n; j++) {
    if ((i === 0 && j === 0) || (i === 0 && j === n - 1) || (i === n - 1 && j === 0)) continue;
    for (let dy = -2; dy <= 2; dy++) for (let dx = -2; dx <= 2; dx++) set(al[i] + dx, al[j] + dy, Math.max(Math.abs(dx), Math.abs(dy)) !== 1);
  }
  const drawFormat = (mask) => {
    const dataF = (0 << 3) | mask; // M = 00
    let rem = dataF;
    for (let i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >>> 9) * 0x537);
    const fb = ((dataF << 10) | rem) ^ 0x5412;
    const bit = (i) => ((fb >>> i) & 1) !== 0;
    for (let i = 0; i <= 5; i++) set(8, i, bit(i));
    set(8, 7, bit(6)); set(8, 8, bit(7)); set(7, 8, bit(8));
    for (let i = 9; i < 15; i++) set(14 - i, 8, bit(i));
    for (let i = 0; i < 8; i++) set(size - 1 - i, 8, bit(i));
    for (let i = 8; i < 15; i++) set(8, size - 15 + i, bit(i));
    set(8, size - 8, true);
  };
  drawFormat(0);
  if (ver >= 7) {
    let rem = ver;
    for (let i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >>> 11) * 0x1f25);
    const vb = (ver << 12) | rem;
    for (let i = 0; i < 18; i++) {
      const dark = ((vb >>> i) & 1) !== 0;
      const a = size - 11 + (i % 3);
      const b = Math.floor(i / 3);
      set(a, b, dark);
      set(b, a, dark);
    }
  }
  let bi = 0;
  for (let right = size - 1; right >= 1; right -= 2) {
    if (right === 6) right = 5;
    for (let vert = 0; vert < size; vert++) {
      for (let j = 0; j < 2; j++) {
        const x = right - j;
        const upward = ((right + 1) & 2) === 0;
        const y = upward ? size - 1 - vert : vert;
        if (!fn[y][x] && bi < code.length * 8) {
          mods[y][x] = ((code[bi >>> 3] >>> (7 - (bi & 7))) & 1) !== 0;
          bi++;
        }
      }
    }
  }
  const maskFn = [
    (x, y) => (x + y) % 2 === 0, (x, y) => y % 2 === 0, (x) => x % 3 === 0, (x, y) => (x + y) % 3 === 0,
    (x, y) => (Math.floor(x / 3) + Math.floor(y / 2)) % 2 === 0, (x, y) => ((x * y) % 2) + ((x * y) % 3) === 0,
    (x, y) => (((x * y) % 2) + ((x * y) % 3)) % 2 === 0, (x, y) => (((x + y) % 2) + ((x * y) % 3)) % 2 === 0
  ];
  const applyMask = (m) => {
    for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) if (!fn[y][x] && maskFn[m](x, y)) mods[y][x] = !mods[y][x];
  };
  const penalty = () => {
    let p = 0;
    let dark = 0;
    for (let y = 0; y < size; y++) {
      for (const horiz of [true, false]) {
        let run = 1;
        for (let i = 1; i < size; i++) {
          const a = horiz ? mods[y][i] : mods[i][y];
          const b = horiz ? mods[y][i - 1] : mods[i - 1][y];
          if (a === b) { run++; if (run === 5) p += 3; else if (run > 5) p++; } else run = 1;
        }
      }
      for (let x = 0; x < size; x++) {
        if (mods[y][x]) dark++;
        if (x < size - 1 && y < size - 1 && mods[y][x] === mods[y][x + 1] && mods[y][x] === mods[y + 1][x] && mods[y][x] === mods[y + 1][x + 1]) p += 3;
      }
    }
    p += Math.floor(Math.abs(dark * 20 - size * size * 10) / (size * size)) * 10;
    return p;
  };
  let best = forceMask;
  if (best == null) {
    let bestP = Infinity;
    for (let m = 0; m < 8; m++) {
      applyMask(m); drawFormat(m);
      const p = penalty();
      if (p < bestP) { bestP = p; best = m; }
      applyMask(m);
    }
  }
  applyMask(best);
  drawFormat(best);
  return { size, mods, version: ver, mask: best };
}

/** QR kód jako SVG (s bílým okrajem 4 moduly). */
export function qrSvg(text, px) {
  const q = qrMatrix(text);
  if (!q) return "";
  const s = q.size + 8;
  let d = "";
  for (let y = 0; y < q.size; y++) for (let x = 0; x < q.size; x++) if (q.mods[y][x]) d += "M" + (x + 4) + " " + (y + 4) + "h1v1h-1z";
  return '<svg class="qr" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ' + s + " " + s + '" width="' + (px || 220) + '" height="' + (px || 220) + '" shape-rendering="crispEdges"><rect width="' + s + '" height="' + s + '" fill="#fff"/><path d="' + d + '" fill="#000"/></svg>';
}

/* ---------- Sdílení návrhu: bez hesel a tajných údajů ---------- */
/** Kopie návrhu, kterou jde bezpečně poslat dál (bez Wi-Fi, MQTT a adres zpráv). */
export function shareableConfig(cfg) {
  const c = JSON.parse(JSON.stringify(cfg || {}));
  delete c.wifi;
  delete c.mqtt;
  delete c.bakeId;
  delete c.security;  // otisk PINu
  if (c.espnow) { c.espnow.group = ""; delete c.espnow.groupSet; c.espnow.share = false; }
  for (const b of c.blocks || []) {
    if (b.kind === "notify") { b.target = ""; b.token = ""; delete b.targetSet; delete b.tokenSet; }
  }
  return c;
}
/** Načte cizí návrh, ale ponechá vlastní Wi-Fi, MQTT a adresy zpráv u stejných id. Vrací { config, error }. */
export function importConfig(current, incoming) {
  if (!incoming || typeof incoming !== "object" || !Array.isArray(incoming.blocks)) return { config: null, error: "Tohle není návrh Plugo (chybí seznam prvků)." };
  if (incoming.blocks.length > 32) return { config: null, error: "Návrh má víc než 32 prvků." };
  if (incoming.blocks.some((b) => !b || typeof b !== "object" || Array.isArray(b))) return { config: null, error: "Tohle není návrh Plugo (poškozený seznam prvků)." };
  const next = JSON.parse(JSON.stringify(incoming));
  next.version = current.version || next.version || 1;
  if (current.wifi) next.wifi = JSON.parse(JSON.stringify(current.wifi)); else delete next.wifi;
  if (current.mqtt) next.mqtt = JSON.parse(JSON.stringify(current.mqtt)); else delete next.mqtt;
  if (current.bakeId) next.bakeId = current.bakeId;
  if (current.security) next.security = JSON.parse(JSON.stringify(current.security)); else delete next.security;
  if (current.espnow && next.espnow && !next.espnow.group && (current.espnow.group || current.espnow.groupSet)) {
    next.espnow.group = current.espnow.group || "";
    if (current.espnow.groupSet) next.espnow.groupSet = true;
  }
  for (const b of next.blocks) {
    if (b.kind !== "notify") continue;
    const mine = (current.blocks || []).find((x) => x.id === b.id && x.kind === "notify");
    if (mine && !b.target) {
      b.target = mine.target; b.token = mine.token; b.service = mine.service;
      if (mine.targetSet) b.targetSet = true; else delete b.targetSet;
      if (mine.tokenSet) b.tokenSet = true; else delete b.tokenSet;
    }
  }
  const err = validate(next);
  if (err) return { config: null, error: "Návrh nejde použít: " + err };
  return { config: next, error: "" };
}

/* ---------- Rychlá světelná křivka ---------- */
/** Náběh od–do na jas, drž do, doběh do nuly → body křivky (minuty dne). Null, když časy nejdou po sobě. */
export function rampPoints(upFrom, upTo, level, holdTo, downTo) {
  const t = [upFrom, upTo, holdTo, downTo].map((x) => Math.round(Number(x)));
  if (t.some((x) => !Number.isFinite(x) || x < 0 || x > 1439)) return null;
  for (let i = 1; i < 4; i++) if (t[i] <= t[i - 1]) return null;
  const v = clamp(Math.round(Number(level) || 0), 0, 100);
  return [{ t: t[0], v: 0 }, { t: t[1], v }, { t: t[2], v }, { t: t[3], v: 0 }];
}
/** Stejná křivka posunutá o N minut (přes půlnoc se přetočí). */
export function shiftPoints(points, minutes) {
  const d = Math.round(Number(minutes) || 0);
  const out = [];
  for (const p of points || []) {
    const t = ((Math.round(Number(p.t)) + d) % 1440 + 1440) % 1440;
    if (!out.some((q) => q.t === t)) out.push({ t, v: clamp(Math.round(Number(p.v) || 0), 0, 100) });
  }
  return out.sort((a, b) => a.t - b.t);
}

/* ---------- Návrh od AI chatu (kopírovat → vložit) ---------- */
const AI_SET_KEYS = ["name", "pin", "pin2", "points", "mode", "inMin", "inMax", "outMin", "outMax", "invert", "offset", "scale", "fadeMs", "autoOffSec", "pinned"];
const AI_SENT_KEYS = ["type", "src", "target", "op", "value", "value2", "dir", "state", "start", "end", "act", "level", "holdMin", "maxMin", "delaySec", "pulseSec", "onSec", "offSec"];
const aiTime = (v) => typeof v === "string" && /^\d{1,2}:\d{2}$/.test(v.trim()) ? minutesFromTime(v.trim().padStart(5, "0")) : Math.round(Number(v));

/** Zadání pro libovolný AI chat: co Plugo umí, co je v návrhu a co uživatel chce. Anglicky (AI rozumí), odpověď v jazyce uživatele. */
export function aiPrompt(config, request, opts) {
  const o = opts || {};
  const blocks = (config && config.blocks) || [];
  const cards = blocks.map((b) => {
    const extra = [];
    if (needsPin(b) && Number(b.pin) >= 0) extra.push("pin " + b.pin + (pinRole(b) === "i2c" || pinRole(b) === "dual" ? "/" + b.pin2 : ""));
    const u = unitOf(b);
    if (u) extra.push("unit " + u);
    if (b.mode) extra.push("mode " + b.mode + (b.mode === "level" ? " (inMin " + b.inMin + " cm)" : ""));
    if (b.kind === "pwm_curve" && Array.isArray(b.points)) extra.push("points " + b.points.map((p) => hhmm(p.t) + "=" + Math.round(p.v) + "%").join(" "));
    if (b.kind === "rule" && b.ux && b.ux.sentence) extra.push("does: " + sentenceText(b.ux.sentence, config));
    return "- " + b.id + " | " + b.kind + (b.source ? "/" + b.source : "") + " | " + b.name + (extra.length ? " | " + extra.join(", ") : "");
  }).join("\n") || "- (none yet)";
  const presets = PRESETS.filter((p) => !["link", "i2c-bus", "onewire-bus", "spi-bus", "schedule", "sim-temp"].includes(p.id))
    .map((p) => p.id + " = " + p.name + " (" + p.block.kind + (p.block.source ? "/" + p.block.source : "") + ")").join("\n");
  return [
    "You are helping a beginner set up Plugo, a no-code controller for ESP32 boards (relays, PWM lights, sensors, automations).",
    "Turn the user's request into changes of their Plugo design.",
    "",
    "HOW TO ANSWER",
    "1. If something important is unclear (which card/relay/sensor, tank height, which pin a new device uses, light colour channels), ask short questions in the user's language and do NOT output JSON yet.",
    "2. When everything is clear, output exactly ONE ```json code block in this format, then one or two sentences in the user's language saying what it does:",
    '{"plugo":1,',
    ' "add":[{"ref":"n1","preset":"<preset id>","name":"<card name>","pin":5,"set":{...}}],',
    ' "change":[{"id":"<existing card id>","set":{...}}],',
    ' "rules":[{"name":"<automation name>","sentence":{...}}]}',
    "All three lists are optional. Use existing cards whenever they fit; never invent ids. New cards get a \"ref\" (n1, n2…) that rules can use instead of an id. \"pin\" is optional (Plugo picks a free pin).",
    "",
    "\"set\" keys: name, pin, pin2, points, mode, inMin, inMax, outMin, outMax, invert, offset, scale, fadeMs, autoOffSec (relay switches itself off after N s), pinned.",
    "Light curve (kind pwm_curve): \"points\":[[\"06:00\",0],[\"08:00\",80],[\"20:00\",80],[\"22:00\",0]] — brightness % at times of day, linear between points, held before the first and after the last point.",
    "Distance sensors (vl53l0x, vl53l1x, hcsr04) measure from the sensor down to the water surface. For water level use \"set\":{\"mode\":\"level\",\"inMin\":<cm from sensor to tank bottom>} — the card then shows water height in cm.",
    "",
    "AUTOMATION SENTENCES (\"sentence\"; src/target = card id or ref; times \"HH:MM\"):",
    "- range (keep within limits): src numeric, value < value2. dir \"low\": when src drops below value do act on target, stop when it rises above value2. dir \"high\": when src rises above value2 do act, stop when it drops below value.",
    "- threshold: src numeric, op \"gt\"|\"lt\", value.",
    "- window: src numeric, value, value2, dir \"in\"|\"out\".",
    "- time: start, end — every day from start to end.",
    "- state: src on/off card or binary sensor, state \"on\"|\"off\", holdMin (keep on N more minutes).",
    "- pulse: src, state, pulseSec — short pulse on target.",
    "- toggle: src button, state — each press toggles target.",
    "- cycle: onSec, offSec, start/end (equal = all day).",
    "- lost: src sensor stops measuring for delaySec.",
    "Common: act \"on\"|\"off\"|\"pwm\" (with level 0–100), maxMin = safety: target stays on at most N minutes (ALWAYS set it for pumps, valves and heaters, e.g. 5–15), delaySec = condition must last N s first.",
    "ONE AUTOMATION, SEVERAL ACTIONS: when one condition should do several things, write ONE rule and put the other actions in \"also\" next to \"sentence\": \"also\":[{\"target\":\"n4\",\"act\":\"on\"},{\"target\":\"n7\",\"act\":\"pwm\",\"level\":60},{\"target\":\"n2\",\"act\":\"on\",\"maxMin\":10}]. Never split one condition into many rules. The user thinks of it as one automation.",
    "Actions only apply while the condition holds; when it stops, the card goes back to its normal state (schedule/curve/manual). So \"act\":\"off\" means \"keep it off while the condition holds\".",
    "",
    "LIMITS: at most 32 cards in total. Never touch Wi-Fi. One card per physical device. Lights with several colour channels = one pwm_curve card per channel.",
    "",
    "BOARD: " + (o.board || "ESP32") + (o.freePins && o.freePins.length ? "; free pins: " + o.freePins.join(", ") : ""),
    "",
    "CURRENT CARDS (id | kind/source | name | details):",
    cards,
    "",
    "PRESETS for new cards (preset id = name (kind/source)):",
    presets,
    "",
    "USER REQUEST:",
    String(request || "").trim()
  ].join("\n");
}

/** Z odpovědi AI vytáhne JSON návrhu. */
export function aiParse(answer) {
  const txt = String(answer || "");
  const fence = txt.match(/```(?:json)?\s*([\s\S]*?)```/i);
  let body = fence ? fence[1] : "";
  if (!body) {
    const a = txt.indexOf("{"), b = txt.lastIndexOf("}");
    if (a >= 0 && b > a) body = txt.slice(a, b + 1);
  }
  if (!body.trim()) return { error: "V odpovědi není návrh (blok s kódem). AI se možná na něco ptá — odpověz jí v chatu a vlož až další odpověď." };
  let plan;
  try { plan = JSON.parse(body); } catch (e) { return { error: "Návrh od AI se nedá přečíst (chyba v kódu). Zkopíruj celou odpověď znovu, nebo AI požádej, ať ho pošle ještě jednou." }; }
  if (!plan || typeof plan !== "object" || Array.isArray(plan)) return { error: "Návrh od AI nemá tvar, kterému Plugo rozumí. Nejspíš jsi nevložil celou odpověď, nebo AI nedodržela formát ze zadání — požádej ji: „pošli návrh znovu přesně ve formátu ze zadání“." };
  for (const k of ["add", "change", "rules"]) if (plan[k] != null && !Array.isArray(plan[k])) return { error: "V návrhu od AI má část „" + k + "“ špatný tvar (má to být seznam […]). Požádej AI: „pošli návrh znovu přesně ve formátu ze zadání“." };
  if (!(plan.add || []).length && !(plan.change || []).length && !(plan.rules || []).length) return { error: "Návrh od AI je prázdný — nic nepřidává ani nemění. Napiš AI v chatu podrobněji, co má Plugo dělat." };
  return { plan };
}

/** Automatizace se stejnou podmínkou (liší se jen v tom, co ovládají) → jedna automatizace s víc akcemi. */
function aiGroupRules(rules) {
  const cond = (s) => JSON.stringify(["type", "src", "op", "value", "value2", "dir", "state", "start", "end", "delaySec", "holdMin", "pulseSec", "onSec", "offSec"].map((k) => s && s[k] != null ? String(s[k]) : ""));
  const out = [];
  const byKey = new Map();
  for (const r of rules) {
    const s = r && r.sentence;
    if (!s || !s.target) { out.push(r); continue; }
    const key = cond(s);
    const first = byKey.get(key);
    if (!first) {
      const copy = Object.assign({}, r, { also: Array.isArray(r.also) ? r.also.slice() : [], names: [String(r.name || "")] });
      byKey.set(key, copy);
      out.push(copy);
      continue;
    }
    first.also.push({ target: s.target, act: s.act, level: s.level, maxMin: s.maxMin }, ...(Array.isArray(r.also) ? r.also : []));
    first.names.push(String(r.name || ""));
  }
  for (const r of out) {
    if (!r.names) continue;
    if (r.names.length > 1) {
      const heads = r.names.map((n) => n.split(/\s[–—-]\s/)[0].trim());
      if (heads[0] && heads.every((h) => h === heads[0])) r.name = heads[0];
    }
    delete r.names;
  }
  return out;
}
/** Další akce na stejný signál jako hlavní akce věty (před její pojistkou „nejdéle N min“; každá akce může mít vlastní). */
function aiAddActions(graph, s, also) {
  const node = (id) => graph.nodes.find((n) => n.id === id);
  const into = (id) => graph.edges.filter((e) => e.to === id);
  const mains = graph.nodes.filter((n) => n.kind === "act" && n.cardId === s.target);
  let y = Math.max(0, ...graph.nodes.map((n) => Number(n.y) || 0)) + 130;
  for (const main of mains) {
    let base = into(main.id)[0];
    if (!base) continue;
    const g = node(base.from);
    if (g && g.kind === "gate" && g.join === "and") {
      const tmEdge = into(g.id).find((e) => { const t = node(e.from); return t && t.join === "timeout"; });
      if (tmEdge) base = into(tmEdge.from)[0] || base;
    }
    const x0 = Number(main.x) || 0;
    for (const a of also) {
      const act = { id: sid("a"), kind: "act", cardId: a.target, act: a.act, value: a.act === "pwm" ? a.level : 0, x: x0, y };
      const sec = Math.round(a.maxMin * 60);
      if (sec > 0) {
        const tm = { id: sid("g"), kind: "gate", join: "timeout", value: sec, x: x0 - 480, y: y + 60 };
        const and = { id: sid("g"), kind: "gate", join: "and", x: x0 - 240, y };
        graph.nodes.push(tm, and, act);
        graph.edges.push({ id: sid("e"), from: base.from, fromPort: base.fromPort, to: tm.id, toPort: "in" },
          { id: sid("e"), from: base.from, fromPort: base.fromPort, to: and.id, toPort: "in" },
          { id: sid("e"), from: tm.id, fromPort: "no", to: and.id, toPort: "in" },
          { id: sid("e"), from: and.id, fromPort: "yes", to: act.id, toPort: "in" });
        y += 200;
      } else {
        graph.nodes.push(act);
        graph.edges.push({ id: sid("e"), from: base.from, fromPort: base.fromPort, to: act.id, toPort: "in" });
        y += 110;
      }
    }
  }
}
function aiSet(block, set) {
  for (const k of AI_SET_KEYS) {
    if (!set || !(k in set)) continue;
    const v = set[k];
    if (k === "points") {
      if (!Array.isArray(v)) continue;
      const pts = v.map((p) => Array.isArray(p) ? { t: aiTime(p[0]), v: Number(p[1]) } : { t: aiTime(p && p.t), v: Number(p && p.v) })
        .filter((p) => Number.isFinite(p.t) && p.t >= 0 && p.t <= 1439 && Number.isFinite(p.v))
        .map((p) => ({ t: p.t, v: clamp(Math.round(p.v), 0, 100) }))
        .sort((a, b) => a.t - b.t)
        .filter((p, i, a) => !i || p.t !== a[i - 1].t);
      if (pts.length) block.points = pts.slice(0, 48);
    } else if (k === "name") { if (String(v).trim()) block.name = String(v).trim().slice(0, 40); }
    else if (k === "mode") block.mode = String(v);
    else if (k === "invert" || k === "pinned") block[k] = !!v;
    else if (Number.isFinite(Number(v))) block[k] = Number(v);
  }
  if (isDistanceSensor(block)) normalizeDistance(block);
}

/**
 * Návrh od AI → nový návrh. helpers: { nid(), placePins(block, cfg) → "" nebo chyba }.
 * Vrací { config, lines } nebo { error }. Původní config se nemění.
 */
const FIX = " Napiš to AI v chatu a vlož sem její novou odpověď.";
export function aiApply(config, plan, helpers) {
  const h = helpers || {};
  const cfg = JSON.parse(JSON.stringify(config || { blocks: [] }));
  const lines = [];
  const warn = (t) => lines.push("⚠️ " + t);
  const added = [];
  const refs = Object.create(null);  // odkaz „constructor“ by jinak vrátil funkci
  const ids = new Set(cfg.blocks.map((b) => b.id));
  const resolve = (x) => refs[x] || (ids.has(x) ? x : "");
  let order = cfg.blocks.reduce((m, b) => Math.max(m, Number(b.order) || 0), 0);
  const newId = () => { let id; do { id = h.nid ? h.nid() : sid("b"); } while (ids.has(id)); ids.add(id); return id; };
  for (const [ai, a] of (plan.add || []).entries()) {
    const preset = PRESETS.find((p) => p.id === (a && a.preset));
    if (!preset) return { error: "AI chce přidat prvek „" + String(a && a.preset) + "“, který Plugo nezná (AI si ho nejspíš vymyslela). Napiš jí: „použij jen prvky ze seznamu v zadání“ a vlož sem novou odpověď." };
    const b = JSON.parse(JSON.stringify(preset.block));
    b.id = newId();
    b.name = a.name ? String(a.name).trim().slice(0, 40) : preset.name;
    b.pinned = true;
    b.order = ++order;
    if (a.pin != null && Number.isFinite(Number(a.pin))) b.pin = Number(a.pin);
    aiSet(b, a.set);
    const asked = a.pin != null && Number.isFinite(Number(a.pin)) ? Number(a.pin) : null;
    const holder = asked != null ? cfg.blocks.find((x) => Number(x.pin) === asked || Number(x.pin2) === asked) : null;
    // náhradní pin nebrat z těch, které AI chce pro další karty (jinak by se posunuly všechny)
    const later = (plan.add || []).slice(ai + 1).map((x) => Number(x && x.pin)).filter(Number.isFinite);
    const err = h.placePins ? h.placePins(b, cfg, asked != null, later) : "";
    if (err) return { error: b.name + ": " + err };
    cfg.blocks.push(b);
    if (a.ref) refs[String(a.ref)] = b.id;
    added.push({ i: ai, id: b.id });
    lines.push("➕ Přidám „" + b.name + "“ (" + preset.name + (needsPin(b) && Number(b.pin) >= 0 ? ", GPIO " + b.pin : "") + ")" +
      (asked != null && needsPin(b) && Number(b.pin) !== asked
        ? (holder ? " — AI chtěla GPIO " + asked + ", ten už má „" + holder.name + "“, proto volný GPIO " + b.pin
          : " — AI chtěla GPIO " + asked + ", ten se pro tuhle kartu nehodí (na desce není nebo neumí, co karta potřebuje), proto GPIO " + b.pin) + ". Jiný vybereš níž."
        : ""));
  }
  for (const c of plan.change || []) {
    const b = cfg.blocks.find((x) => x.id === (c && c.id));
    if (!b) { warn("AI chce upravit kartu „" + String(c && c.id) + "“, kterou tvůj návrh nemá — tuhle úpravu vynechám. (Nejspíš jsi mezitím karty měnil, nebo je odpověď k jinému návrhu. Pro jistotu zkopíruj zadání znovu.)"); continue; }
    const before = b.name;
    aiSet(b, c.set);
    lines.push("✏️ Upravím „" + before + "“" + (b.name !== before ? " → „" + b.name + "“" : "") +
      (c.set && c.set.mode === "level" && isDistanceSensor(b) ? " — měří výšku hladiny (čidlo je " + b.inMin + " cm nade dnem)" : "") +
      (c.set && c.set.points && b.points ? ": " + b.points.map((p) => hhmm(p.t) + " " + p.v + " %").join(" → ") : ""));
  }
  for (const a of plan.add || []) {
    const b = cfg.blocks.find((x) => x.id === refs[a && a.ref]);
    if (b && b.kind === "pwm_curve" && a.set && a.set.points) lines.push("💡 „" + b.name + "“: " + b.points.map((p) => hhmm(p.t) + " " + p.v + " %").join(" → "));
  }
  for (let r of aiGroupRules(plan.rules || [])) {
    const src = (r && r.sentence) || {};
    const s = defaultSentence(SENTENCE_TYPES.some((t) => t.id === src.type) ? src.type : "threshold");
    for (const k of AI_SENT_KEYS) if (k in src && k !== "type") s[k] = src[k];
    const ruleName = String(r.name || "Automatizace");
    const missing = (x) => "kartu „" + String(x) + "“, kterou tvůj návrh nemá";
    const why = " (Nejspíš jsi po zkopírování zadání karty mazal nebo měnil, nebo je odpověď k jinému návrhu — zkopíruj zadání znovu a pošli ho AI.)";
    if (src.src != null && src.src !== "" && !resolve(src.src)) { warn("Automatizaci „" + ruleName + "“ vynechám: hlídá " + missing(src.src) + "." + why); continue; }
    // akce na neznámé karty vynechat, zbytek automatizace zachovat
    let acts = [{ target: src.target, act: src.act, level: src.level, maxMin: src.maxMin }, ...(Array.isArray(r.also) ? r.also : [])].filter((x) => x && x.target != null && x.target !== "");
    const bad = acts.filter((x) => !resolve(x.target));
    if (bad.length) warn("„" + ruleName + "“: vynechám " + (bad.length > 1 ? bad.length + " akce, míří" : "akci, míří") + " na " + bad.map((x) => missing(x.target)).join(", ") + "." + why);
    acts = acts.filter((x) => resolve(x.target));
    if (!acts.length && bad.length) { warn("Automatizaci „" + ruleName + "“ vynechám úplně — nezbyla jí žádná akce."); continue; }
    if (acts.length) { const m = acts.shift(); s.target = m.target; s.act = m.act; s.level = m.level; s.maxMin = m.maxMin; }
    r = Object.assign({}, r, { also: acts });
    s.src = resolve(s.src);
    s.target = resolve(s.target);
    if ("start" in src) s.start = aiTime(src.start);
    if ("end" in src) s.end = aiTime(src.end);
    for (const k of ["value", "value2", "level", "holdMin", "maxMin", "delaySec", "pulseSec", "onSec", "offSec"]) s[k] = Number(s[k]) || 0;
    if (s.type === "range" && s.value > s.value2) { const t = s.value; s.value = s.value2; s.value2 = t; }
    const problem = sentenceProblem(s, cfg);
    if (problem) return { error: "Automatizace „" + ruleName + "“: " + problem + FIX };
    const rule = { id: newId(), kind: "rule", name: String(r.name || "Automatizace").trim().slice(0, 40) || "Automatizace", appearance: "veta", pin: -1, pinned: true, order: ++order };
    applySentence(rule, s);
    // víc akcí na stejnou podmínku = pořád jedna automatizace (věta + další akce → tabule s bloky)
    const also = [];
    for (const x of Array.isArray(r.also) ? r.also : []) {
      const target = resolve(x && x.target);
      also.push({ target, act: x.act === "off" ? "off" : x.act === "pwm" ? "pwm" : "on", level: clamp(Number(x.level) || 0, 0, 100), maxMin: Math.max(0, Number(x.maxMin) || 0) });
    }
    let extra = "";
    if (also.length) {
      aiAddActions(rule.graph, s, also);
      sentenceToBlocks(rule);
      const byId = (id) => cfg.blocks.find((b) => b.id === id);
      extra = " A také: " + also.map((x) => (x.act === "off" ? "vypni " : x.act === "pwm" ? "nastav " : "zapni ") + ((byId(x.target) || {}).name || x.target) +
        (x.act === "pwm" ? " na " + x.level + " %" : "") + (x.maxMin > 0 ? " (nejdéle " + fmtNum(x.maxMin) + " min)" : "")).join(", ") + ".";
    }
    cfg.blocks.push(rule);
    lines.push("📖 " + rule.name + ": " + sentenceText(s, cfg) + extra);
  }
  const err = validate(cfg);
  if (err) return { error: err + FIX };
  // upozornění nahoru, ať je vidět hned
  lines.sort((x, y) => (y.startsWith("⚠️") ? 1 : 0) - (x.startsWith("⚠️") ? 1 : 0));
  return { config: cfg, lines, added };
}
