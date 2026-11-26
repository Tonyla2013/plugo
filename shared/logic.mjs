export const CURVE_W = 1000;
export const CURVE_H = 300;

export const USABLE = [1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21, 38, 39, 40, 41, 42, 47, 48];

export const PIN_NOTES = {
  48: "RGB LED desky"
};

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
  ]
};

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
      activeLow: false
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
    text: "Analogový modul PH-4502C. V nastavení jsou napětí při pH 4 a pH 7. Pin nech na GPIO 1–10.",
    block: sensorBlock("pH", "ph", 1, { v4: 3, v7: 2.5, kh: 0 })
  },
  {
    id: "tds",
    group: "Čidla",
    name: "TDS",
    text: "Analogový TDS v ppm. Koeficient bývá 1. Teplota se bere z teploměru, jinak 25 °C.",
    block: sensorBlock("TDS", "tds", 2, { scale: 1 })
  },
  {
    id: "ntc",
    group: "Čidla",
    name: "Teplota modulu pH",
    text: "NTC 10 kΩ z vývodu To na modulu pH. Pin nech na GPIO 1–10.",
    block: sensorBlock("Teplota modulu", "ntc", 10, { metric: "temp" })
  },
  {
    id: "bh1750",
    group: "Čidla",
    name: "BH1750 světlo",
    text: "Osvětlení v luxech. I2C adresa 0x23 nebo 0x5C.",
    block: sensorBlock("Světlo", "bh1750", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "veml7700",
    group: "Čidla",
    name: "VEML7700 světlo",
    text: "Osvětlení v luxech. I2C adresa 0x10.",
    block: sensorBlock("Světlo VEML", "veml7700", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "vl53l0x",
    group: "Čidla",
    name: "VL53L0X vzdálenost",
    text: "Vzdálenost v centimetrech. I2C 0x29. Na sběrnici může být jen jedno ToF čidlo.",
    block: sensorBlock("Vzdálenost", "vl53l0x", 8, { pin2: 9 })
  },
  {
    id: "vl53l1x",
    group: "Čidla",
    name: "VL53L1X vzdálenost",
    text: "Vzdálenost v centimetrech, delší dosah. I2C 0x29.",
    block: sensorBlock("Vzdálenost L1", "vl53l1x", 8, { pin2: 9 })
  },
  {
    id: "as7341",
    group: "Čidla",
    name: "AS7341 PAR",
    text: "PAR v µmol/m²/s ze spektrálního čidla, I2C 0x39. Koeficient doladíš podle metru.",
    block: sensorBlock("PAR", "as7341", 8, { pin2: 9, scale: 1 })
  },
  {
    id: "oled",
    group: "Displej",
    name: "OLED 128×64",
    text: "Malý displej na I2C, adresa 0x3C. Vypisuje připnutá čidla. Velký panel 800×480 bere jen jako inspiraci, na téhle desce neběží.",
    block: {
      kind: "display",
      name: "Displej",
      appearance: "cislo",
      pin: 8,
      pin2: 9,
      source: "ssd1306"
    }
  },
  {
    id: "link",
    group: "Automatizace",
    name: "Když se stane",
    text: "Když se něco stane, udělej toto. Jinak udělej tamto. Umí si i pamatovat, že už se to stalo.",
    block: {
      kind: "rule",
      name: "Když se stane",
      appearance: "veta",
      pin: -1,
      join: "and",
      when: [{ id: "", op: "gt", value: 26, not: false }],
      reset: [],
      then: [{ id: "", act: "pwm", value: 50 }],
      else: [{ id: "", act: "pwm", value: 100 }]
    }
  }
];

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

export function pinRole(block) {
  if (!block) return "none";
  if (block.kind === "rule") return "none";
  if (block.kind === "display") return "i2c";
  if (block.kind === "temperature") return block.source === "ds18b20" ? "exclusive" : "none";
  if (block.kind === "sensor") {
    const source = block.source;
    if (source === "dht11" || source === "dht22") return "dht";
    if (source === "sht31" || source === "bh1750" || source === "veml7700" || source === "vl53l0x" || source === "vl53l1x" || source === "as7341") return "i2c";
    if (source === "ph" || source === "tds" || source === "ntc") return "exclusive";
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
  return block.source === "dht11" || block.source === "dht22" || block.source === "sht31" || block.source === "ntc";
}

export function isValueSource(block) {
  return !!(block && (block.kind === "temperature" || block.kind === "sensor"));
}

export function unitOf(block) {
  if (!block) return "";
  if (block.metric === "hum") return "%";
  switch (block.source) {
    case "ph": return "pH";
    case "tds": return "ppm";
    case "bh1750":
    case "veml7700": return "lx";
    case "vl53l0x":
    case "vl53l1x": return "cm";
    case "as7341": return "µmol";
    default: return block.kind === "display" ? "" : "°C";
  }
}

export function sourceLabel(block) {
  const names = {
    sim: "Simulace",
    ds18b20: "DS18B20",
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

export function scheduleOn(windows, minute) {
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
  const kinds = new Set(["pwm_curve", "pwm_map", "digital_out", "digital_schedule", "temperature", "thermostat", "sensor", "display", "rule"]);
  const sensorSources = new Set(["dht11", "dht22", "sht31", "ph", "tds", "ntc", "bh1750", "veml7700", "vl53l0x", "vl53l1x", "as7341"]);
  const ids = new Set();
  const exclusive = new Map();
  const dhtPins = new Map();
  let bus = null;
  for (const b of config.blocks) {
    if (!b.id || ids.has(b.id)) return "Duplicitní nebo prázdný prvek.";
    ids.add(b.id);
    if (!b.name || !String(b.name).trim()) return "Prvek nemá název.";
    if (!kinds.has(b.kind)) return "Neznámý typ prvku.";
    if (b.kind === "sensor" && !sensorSources.has(b.source)) return "Neznámé čidlo u „" + b.name + "“.";
    if (b.kind === "display" && b.source && b.source !== "ssd1306") return "Neznámý displej u „" + b.name + "“.";
    const role = pinRole(b);
    if (role !== "none") {
      const pin = Number(b.pin);
      if (!USABLE.includes(pin)) return "GPIO " + b.pin + " u „" + b.name + "“ nelze použít.";
      if (role === "i2c") {
        const scl = Number(b.pin2);
        if (!USABLE.includes(scl)) return "SCL u „" + b.name + "“ nelze použít.";
        if (scl === pin) return "SDA a SCL u „" + b.name + "“ musí být různé.";
        if (bus && (bus.sda !== pin || bus.scl !== scl)) return "I2C může být jen jedna sběrnice. „" + bus.name + "“ a „" + b.name + "“ se liší.";
        bus = { sda: pin, scl, name: b.name };
      } else if (role === "dht") {
        const prev = dhtPins.get(pin);
        if (prev && prev.source !== b.source) return "GPIO " + pin + " je u „" + prev.name + "“ i u „" + b.name + "“.";
        dhtPins.set(pin, { source: b.source, name: b.name });
      } else if (exclusive.has(pin)) {
        return "GPIO " + pin + " je u „" + exclusive.get(pin) + "“ i u „" + b.name + "“.";
      } else exclusive.set(pin, b.name);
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
  }
  if (bus && (exclusive.has(bus.sda) || exclusive.has(bus.scl) || dhtPins.has(bus.sda) || dhtPins.has(bus.scl))) {
    return "GPIO sběrnice I2C je už použité jiným prvkem.";
  }
  for (const [pin, info] of dhtPins) {
    if (exclusive.has(pin)) return "GPIO " + pin + " je u „" + exclusive.get(pin) + "“ i u „" + info.name + "“.";
  }
  const ops = new Set(["gt", "lt", "gte", "lte", "eq", "on", "off"]);
  const acts = new Set(["pwm", "on", "off", "own"]);
  for (const b of config.blocks) {
    if (b.kind !== "rule") continue;
    if ((b.when || []).length > 8 || (b.reset || []).length > 8 || (b.then || []).length > 8 || (b.else || []).length > 8) return "„" + b.name + "“ má příliš mnoho řádků.";
    const fns = new Set(["and", "or", "xor", "nand", "nor", "not", "rs"]);
    if (b.join && !fns.has(b.join)) return "„" + b.name + "“ má neznámou funkci.";
    for (const row of [...(b.when || []), ...(b.reset || [])]) {
      if (row.id && !ids.has(row.id)) return "„" + b.name + "“ odkazuje na neznámou kartu.";
      if (row.op && !ops.has(row.op)) return "„" + b.name + "“ má neznámou podmínku.";
    }
    for (const row of [...(b.then || []), ...(b.else || [])]) {
      if (!row.id) continue;
      if (!ids.has(row.id)) return "„" + b.name + "“ odkazuje na neznámou kartu.";
      const target = config.blocks.find((x) => x.id === row.id);
      const writable = target && (target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_out" || target.kind === "digital_schedule");
      if (!writable) return "„" + b.name + "“ může nastavit jen světlo nebo spínač.";
      if (row.act && !acts.has(row.act)) return "„" + b.name + "“ má neznámou akci.";
    }
  }
  return "";
}

export function evaluate(config, secondOfDay, simSeconds, memory) {
  const minute = secondOfDay / 60;
  const values = {};
  for (const b of config.blocks) {
    if (b.kind === "temperature") {
      if (b.source === "sim") values[b.id] = { temp: simTemp(simSeconds) + (Number(b.offset) || 0), valid: true };
      else values[b.id] = { temp: null, valid: false };
    } else if (b.kind === "sensor") {
      values[b.id] = { temp: null, valid: false };
    }
  }
  const out = {};
  for (const b of config.blocks) {
    if (b.kind === "temperature" || b.kind === "sensor") {
      out[b.id] = values[b.id];
    } else if (b.kind === "pwm_curve") {
      const manual = !!b.manual;
      const value = clamp(manual ? Number(b.manualValue) || 0 : curveValue(b.points, minute), 0, 100);
      out[b.id] = { out: value, manual };
    } else if (b.kind === "pwm_map") {
      const src = values[b.input];
      const manual = !!b.manual;
      let value = 0;
      if (manual) value = clamp(Number(b.manualValue) || 0, 0, 100);
      else if (src && src.valid) value = clamp(mapRange(src.temp, b.inMin, b.inMax, b.outMin, b.outMax), 0, 100);
      out[b.id] = { out: value, manual, valid: !!(src && src.valid) || manual, temp: src ? src.temp : null };
    } else if (b.kind === "digital_out") {
      out[b.id] = { output: !!b.on };
    } else if (b.kind === "digital_schedule") {
      const auto = scheduleOn(b.windows || [], Math.floor(minute));
      out[b.id] = { output: b.manual ? !!b.on : auto, manual: !!b.manual };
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
    } else if (b.kind === "rule") {
      out[b.id] = { output: false, valid: false };
    }
  }
  applyRules(config, out, memory);
  return out;
}

function ruleFn(rule) {
  const fn = rule && rule.join;
  if (fn === "or" || fn === "xor" || fn === "nand" || fn === "nor" || fn === "not" || fn === "rs") return fn;
  return "and";
}

function gateLevel(fn, bits) {
  if (!bits.length) return null;
  if (fn === "not") return bits[0] === null ? null : !bits[0];
  if (fn === "xor") {
    if (bits.length < 2 || bits.some((b) => b === null)) return null;
    return bits.filter(Boolean).length % 2 === 1;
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

function blockReading(block, live) {
  if (!block || !live) return null;
  if (block.kind === "temperature" || block.kind === "sensor") {
    if (!live.valid || live.temp == null) return null;
    return Number(live.temp);
  }
  if (block.kind === "pwm_curve" || block.kind === "pwm_map") return Number(live.out) || 0;
  if (block.kind === "rule") {
    if (!live.valid) return null;
    return live.output ? 1 : 0;
  }
  if (block.kind === "digital_out" || block.kind === "digital_schedule" || block.kind === "thermostat") {
    return live.output ? 1 : 0;
  }
  return null;
}

function conditionHit(cond, blocks, out) {
  const src = blocks.find((b) => b.id === cond.id);
  if (!src) return null;
  const n = blockReading(src, out[src.id]);
  if (n == null) return null;
  const op = cond.op || "gt";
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

function applyAction(act, blocks, out) {
  const target = blocks.find((b) => b.id === act.id);
  if (!target) return;
  const writable = target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_out" || target.kind === "digital_schedule";
  if (!writable) return;
  if (target.manual && (target.kind === "pwm_curve" || target.kind === "pwm_map" || target.kind === "digital_schedule")) return;
  if (act.act === "own") return;
  const live = out[target.id] || (out[target.id] = {});
  if (act.act === "pwm" && (target.kind === "pwm_curve" || target.kind === "pwm_map")) {
    live.out = clamp(act.value, 0, 100);
  } else if (act.act === "on" || act.act === "off") {
    if (target.kind === "digital_out" || target.kind === "digital_schedule") live.output = act.act === "on";
  }
}

function applyRules(config, out, memory) {
  const mem = memory || {};
  const rules = config.blocks.filter((b) => b.kind === "rule").sort((a, b) => (Number(a.order) || 0) - (Number(b.order) || 0));
  for (const rule of rules) {
    const bits = (rule.when || []).filter((c) => c && c.id).map((c) => conditionHit(c, config.blocks, out));
    const fn = ruleFn(rule);
    let hit;
    if (fn === "rs") {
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
      hit = gateLevel(fn, bits);
      out[rule.id] = { output: !!hit, valid: hit !== null };
      if (hit === null) continue;
    }
    for (const act of (hit ? rule.then : rule.else) || []) applyAction(act, config.blocks, out);
  }
}
