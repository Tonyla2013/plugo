import assert from "node:assert/strict";
import fs from "node:fs";
import {
  applyPwmGroupSchedulePreset,
  calculateAnalogDaylightWindow,
  curveValue,
  evaluate,
  mapRange,
  pwmGroupDaylightShiftMinutes,
  scheduleOn,
  segmentText,
  shiftCurvePoints,
  simTemp,
  thermostatNext,
  validate
} from "./logic.mjs";

const def = JSON.parse(fs.readFileSync(new URL("./default.json", import.meta.url), "utf8"));

assert.equal(validate(def), "");
assert.equal(curveValue(def.blocks[0].points, 360), 0);
assert.equal(curveValue(def.blocks[0].points, 540), 50);
assert.equal(curveValue(def.blocks[0].points, 720), 100);
assert.equal(curveValue(def.blocks[0].points, 900), 100);
assert.equal(curveValue(def.blocks[0].points, 1080), 100);
assert.equal(curveValue(def.blocks[0].points, 1170), 50);
assert.equal(curveValue(def.blocks[0].points, 1260), 0);
assert.equal(curveValue(def.blocks[0].points, 200), 0);
assert.equal(curveValue(def.blocks[0].points, 1400), 0);

assert.equal(segmentText(def.blocks[0].points, 120), "Do 06:00 drží 0 %");
assert.equal(segmentText(def.blocks[0].points, 540), "06:00–12:00 stoupá");
assert.equal(segmentText(def.blocks[0].points, 900), "12:00–18:00 drží 100 %");
assert.equal(segmentText(def.blocks[0].points, 1170), "18:00–21:00 klesá");
assert.equal(segmentText(def.blocks[0].points, 1300), "Od 21:00 drží 0 %");

let on = false;
on = thermostatNext(on, 23, 24, 0.5, "heat", 5, 40);
assert.equal(on, true);
on = thermostatNext(on, 24, 24, 0.5, "heat", 5, 40);
assert.equal(on, true);
on = thermostatNext(on, 24.5, 24, 0.5, "heat", 5, 40);
assert.equal(on, false);
on = thermostatNext(on, 24, 24, 0.5, "heat", 5, 40);
assert.equal(on, false);
on = thermostatNext(on, 23.5, 24, 0.5, "heat", 5, 40);
assert.equal(on, true);

on = false;
on = thermostatNext(on, 26, 25, 0.5, "cool", 5, 40);
assert.equal(on, true);
on = thermostatNext(on, 24.4, 25, 0.5, "cool", 5, 40);
assert.equal(on, false);
on = thermostatNext(on, 4, 25, 0.5, "cool", 5, 40);
assert.equal(on, false);

assert.equal(scheduleOn([{ start: 1320, end: 360 }], 1380), true);
assert.equal(scheduleOn([{ start: 1320, end: 360 }], 180), true);
assert.equal(scheduleOn([{ start: 1320, end: 360 }], 720), false);
assert.equal(scheduleOn([{ start: 1320, end: 360 }], 360), false);
assert.equal(scheduleOn([{ start: 1320, end: 360 }], 1320), true);

assert.equal(mapRange(22, 22, 32, 0, 100), 0);
assert.equal(mapRange(27, 22, 32, 0, 100), 50);
assert.equal(mapRange(32, 22, 32, 0, 100), 100);
assert.equal(mapRange(10, 22, 32, 0, 100), 0);

const mem = {};
const at9 = evaluate(def, 9 * 3600, 0, mem);
assert.ok(Math.abs(at9.pwm1.out - 50) < 0.001);
assert.equal(at9.temp1.valid, true);
assert.equal(at9.temp1.temp, simTemp(0));
assert.equal(at9.therm1.output, true);

const clash = structuredClone(def);
clash.blocks[2].pin = 4;
assert.match(validate(clash), /GPIO 4/);

const sensors = structuredClone(def);
sensors.blocks.push({
  id: "ph1", kind: "sensor", name: "pH", appearance: "cislo", pinned: true, order: 3,
  pin: 1, pin2: -1, source: "ph", metric: "value", offset: 0, v4: 3, v7: 2.5, scale: 1, kh: 4
});
sensors.blocks.push({
  id: "hum1", kind: "sensor", name: "Vlhkost", appearance: "cislo", pinned: true, order: 4,
  pin: 7, pin2: -1, source: "dht22", metric: "hum", offset: 0, v4: 3, v7: 2.5, scale: 1, kh: 0
});
sensors.blocks.push({
  id: "lux1", kind: "sensor", name: "Lux", appearance: "cislo", pinned: true, order: 5,
  pin: 8, pin2: 9, source: "bh1750", metric: "value", offset: 0, v4: 3, v7: 2.5, scale: 1, kh: 0
});
sensors.blocks.push({
  id: "oled", kind: "display", name: "Displej", appearance: "cislo", pinned: true, order: 6,
  pin: 8, pin2: 9, source: "ssd1306"
});
assert.equal(validate(sensors), "");
sensors.blocks.push({
  id: "lux2", kind: "sensor", name: "Další lux", appearance: "cislo", pinned: true, order: 7,
  pin: 10, pin2: 11, source: "veml7700", metric: "value", offset: 0, v4: 3, v7: 2.5, scale: 1, kh: 0
});
assert.match(validate(sensors), /I2C/);

const linked = structuredClone(def);
linked.blocks.push({
  id: "motor", kind: "digital_out", name: "Voda", appearance: "spinac", pinned: true, order: 5,
  pin: 6, on: false, activeLow: false
});
linked.blocks.push({
  id: "r1", kind: "rule", name: "Horko", appearance: "veta", pinned: true, order: 6, pin: -1, join: "and",
  when: [{ id: "temp1", op: "gt", value: 26, not: false }],
  then: [{ id: "pwm1", act: "pwm", value: 50 }, { id: "motor", act: "on" }],
  else: [{ id: "pwm1", act: "pwm", value: 100 }, { id: "motor", act: "off" }]
});
assert.equal(validate(linked), "");
const cool = evaluate(linked, 12 * 3600, 0, {});
assert.equal(cool.r1.valid, true);
assert.equal(cool.r1.output, false);
assert.equal(cool.pwm1.out, 100);
assert.equal(cool.motor.output, false);
const warm = evaluate(linked, 12 * 3600, 30, {});
assert.equal(warm.r1.output, true);
assert.equal(warm.pwm1.out, 50);
assert.equal(warm.motor.output, true);
const held = structuredClone(linked);
held.blocks[0].manual = true;
held.blocks[0].manualValue = 10;
const manual = evaluate(held, 12 * 3600, 30, {});
assert.equal(manual.pwm1.out, 10);
assert.equal(manual.motor.output, true);
const blind = structuredClone(linked);
blind.blocks.find((b) => b.id === "temp1").source = "ds18b20";
const missing = evaluate(blind, 9 * 3600, 0, {});
assert.equal(missing.r1.valid, false);
assert.ok(Math.abs(missing.pwm1.out - 50) < 0.001);
const either = structuredClone(linked);
const rule = either.blocks.find((b) => b.id === "r1");
rule.join = "or";
rule.when.push({ id: "motor", op: "on", not: true });
const orCool = evaluate(either, 12 * 3600, 0, {});
assert.equal(orCool.r1.output, true);
assert.equal(orCool.motor.output, true);

const memRs = {};
const rs = structuredClone(linked);
const rsRule = rs.blocks.find((b) => b.id === "r1");
rsRule.join = "rs";
rsRule.when = [{ id: "temp1", op: "gt", value: 26, not: false }];
rsRule.reset = [{ id: "temp1", op: "lt", value: 24, not: false }];
rsRule.then = [{ id: "pwm1", act: "pwm", value: 50 }];
rsRule.else = [{ id: "pwm1", act: "pwm", value: 100 }];
rs.blocks.push({
  id: "r2", kind: "rule", name: "Voda", appearance: "veta", pinned: true, order: 7, pin: -1, join: "and",
  when: [{ id: "r1", op: "on", not: false }, { id: "temp1", op: "gt", value: 26, not: false }],
  then: [{ id: "motor", act: "on" }],
  else: [{ id: "motor", act: "off" }]
});
assert.equal(validate(rs), "");
const hot = evaluate(rs, 12 * 3600, 30, memRs);
assert.equal(hot.r1.output, true);
assert.equal(hot.pwm1.out, 50);
assert.equal(hot.motor.output, true);
const heldQ = evaluate(rs, 12 * 3600, 10, memRs);
assert.equal(heldQ.r1.output, true);
assert.equal(heldQ.pwm1.out, 50);
assert.equal(heldQ.motor.output, false);
const cleared = evaluate(rs, 12 * 3600, 0, memRs);
assert.equal(cleared.r1.output, false);
assert.equal(cleared.pwm1.out, 100);
const xorCfg = structuredClone(linked);
const xor = xorCfg.blocks.find((b) => b.id === "r1");
xor.join = "xor";
xor.when = [{ id: "temp1", op: "gt", value: 26, not: false }, { id: "motor", op: "on", not: false }];
assert.equal(evaluate(xorCfg, 12 * 3600, 30, {}).r1.output, true);
xorCfg.blocks.find((b) => b.id === "motor").on = true;
assert.equal(evaluate(xorCfg, 12 * 3600, 30, {}).r1.output, false);

const back = structuredClone(linked);
const backRule = back.blocks.find((b) => b.id === "r1");
backRule.then = [{ id: "pwm1", act: "pwm", value: 50 }, { id: "motor", act: "on" }];
backRule.else = [{ id: "motor", act: "off" }, { id: "pwm1", act: "own" }];
assert.equal(validate(back), "");
const restored = evaluate(back, 12 * 3600, 0, {});
assert.equal(restored.pwm1.out, 100);
assert.equal(restored.motor.output, false);
const dimmed = evaluate(back, 12 * 3600, 30, {});
assert.equal(dimmed.pwm1.out, 50);
assert.equal(dimmed.motor.output, true);
const morning = evaluate(back, 9 * 3600, 0, {});
assert.equal(morning.pwm1.out, 50);

const chain = structuredClone(linked);
const chainRule = chain.blocks.find((b) => b.id === "r1");
chainRule.steps = [
  { when: [{ id: "temp1", op: "gt", value: 26, not: false }], then: [{ id: "motor", act: "on" }], else: [] },
  { when: [{ id: "motor", op: "on", not: false }, { id: "temp1", op: "gt", value: 26, not: false }], then: [{ id: "pwm1", act: "pwm", value: 40 }], else: [] }
];
assert.equal(validate(chain), "");
const up = evaluate(chain, 12 * 3600, 30, {});
assert.equal(up.motor.output, true);
assert.equal(up.pwm1.out, 40);
const down = evaluate(chain, 12 * 3600, 0, {});
assert.equal(down.motor.output, false);
assert.equal(down.pwm1.out, 100);

const pairs = structuredClone(linked);
const pairRule = pairs.blocks.find((b) => b.id === "r1");
pairRule.join = "or";
pairRule.when = [
  { id: "temp1", op: "gt", value: 26, not: false },
  { id: "temp1", op: "lt", value: 22, not: false }
];
pairRule.then = [
  { id: "motor", act: "on" },
  { id: "pwm1", act: "pwm", value: 40 }
];
pairRule.else = [];
pairRule.steps = [{ when: pairRule.when, then: pairRule.then, else: [] }];
const pairHot = evaluate(pairs, 12 * 3600, 30, {});
assert.equal(pairHot.motor.output, true);
assert.equal(pairHot.pwm1.out, 100);
const pairCold = evaluate(pairs, 12 * 3600, 90, {});
assert.equal(pairCold.motor.output, false);
assert.equal(pairCold.pwm1.out, 40);
// krok s vlastní spojkou NEBO: hradlo, ne páry (obě akce podle „aspoň jedna podmínka platí“)
const orStep = structuredClone(pairs);
orStep.blocks.find((b) => b.id === "r1").steps[0].join = "or";
const orHot = evaluate(orStep, 12 * 3600, 30, {});
assert.equal(orHot.motor.output, true);
assert.equal(orHot.pwm1.out, 40);

const own = structuredClone(linked);
const ownRule = own.blocks.find((b) => b.id === "r1");
ownRule.join = "or";
ownRule.steps = [
  {
    join: "and",
    when: [
      { id: "temp1", op: "gt", value: 26, not: false },
      { id: "motor", op: "on", not: false }
    ],
    then: [{ id: "pwm1", act: "pwm", value: 10 }],
    else: [{ id: "pwm1", act: "pwm", value: 90 }]
  },
  {
    join: "or",
    when: [{ id: "temp1", op: "gt", value: 26, not: false }],
    then: [{ id: "motor", act: "on" }],
    else: [{ id: "motor", act: "off" }]
  }
];
const ownHot = evaluate(own, 12 * 3600, 30, {});
assert.equal(ownHot.pwm1.out, 90);
assert.equal(ownHot.motor.output, true);

const branch = structuredClone(linked);
const br = branch.blocks.find((b) => b.id === "r1");
br.graph = {
  nodes: [
    { id: "c1", kind: "cond", cardId: "temp1", op: "gt", value: 26, not: false, x: 0, y: 0 },
    { id: "g1", kind: "gate", join: "and", x: 200, y: 0 },
    { id: "g2", kind: "gate", join: "or", x: 200, y: 120 },
    { id: "a1", kind: "act", cardId: "motor", act: "on", value: 0, x: 400, y: 0 },
    { id: "a2", kind: "act", cardId: "pwm1", act: "pwm", value: 40, x: 400, y: 120 }
  ],
  edges: [
    { id: "e1", from: "c1", fromPort: "out", to: "g1", toPort: "in" },
    { id: "e2", from: "g1", fromPort: "yes", to: "a1", toPort: "in" },
    { id: "e3", from: "g1", fromPort: "no", to: "g2", toPort: "in" },
    { id: "e4", from: "g2", fromPort: "yes", to: "a2", toPort: "in" }
  ]
};
assert.equal(validate(branch), "");
const branchHot = evaluate(branch, 12 * 3600, 30, {});
assert.equal(branchHot.motor.output, true);
assert.equal(branchHot.pwm1.out, 100);
const branchCool = evaluate(branch, 12 * 3600, 0, {});
assert.equal(branchCool.motor.output, false);
assert.equal(branchCool.pwm1.out, 40);

const multiAnd = structuredClone(linked);
const ma = multiAnd.blocks.find((b) => b.id === "r1");
ma.graph = {
  nodes: [
    { id: "c1", kind: "cond", cardId: "temp1", op: "gt", value: 26, not: false, x: 0, y: 0 },
    { id: "c2", kind: "cond", cardId: "temp1", op: "lt", value: 40, not: false, x: 0, y: 100 },
    { id: "g1", kind: "gate", join: "and", x: 220, y: 40 },
    { id: "a1", kind: "act", cardId: "motor", act: "on", value: 0, x: 420, y: 40 }
  ],
  edges: [
    { id: "e1", from: "c1", fromPort: "out", to: "g1", toPort: "in" },
    { id: "e2", from: "c2", fromPort: "out", to: "g1", toPort: "in" },
    { id: "e3", from: "g1", fromPort: "yes", to: "a1", toPort: "in" }
  ]
};
assert.equal(validate(multiAnd), "");
assert.equal(evaluate(multiAnd, 12 * 3600, 30, {}).motor.output, true);
assert.equal(evaluate(multiAnd, 12 * 3600, 10, {}).motor.output, false);
assert.equal(evaluate(multiAnd, 12 * 3600, 45, {}).motor.output, false);

const tonCfg = structuredClone(linked);
const tr = tonCfg.blocks.find((b) => b.id === "r1");
tr.graph = {
  nodes: [
    { id: "c1", kind: "cond", cardId: "temp1", op: "gt", value: 26, not: false, x: 0, y: 0 },
    { id: "g1", kind: "gate", join: "ton", value: 2, x: 200, y: 0 },
    { id: "a1", kind: "act", cardId: "motor", act: "on", value: 0, x: 400, y: 0 }
  ],
  edges: [
    { id: "e1", from: "c1", fromPort: "out", to: "g1", toPort: "in" },
    { id: "e2", from: "g1", fromPort: "yes", to: "a1", toPort: "in" }
  ]
};
const tonMem = {};
assert.equal(evaluate(tonCfg, 12 * 3600, 30, tonMem).motor.output, false);
assert.equal(evaluate(tonCfg, 12 * 3600, 32.5, tonMem).motor.output, true);

const inter = structuredClone(linked);
const ir = inter.blocks.find((b) => b.id === "r1");
ir.graph = {
  nodes: [
    { id: "c1", kind: "cond", cardId: "temp1", op: "gt", value: 26, not: false, x: 0, y: 0 },
    { id: "c2", kind: "cond", cardId: "temp1", op: "lt", value: 25, not: false, x: 0, y: 80 },
    { id: "g1", kind: "gate", join: "interlock", x: 220, y: 40 },
    { id: "a1", kind: "act", cardId: "motor", act: "on", value: 0, x: 420, y: 40 }
  ],
  edges: [
    { id: "e1", from: "c1", fromPort: "out", to: "g1", toPort: "in" },
    { id: "e2", from: "c2", fromPort: "out", to: "g1", toPort: "in" },
    { id: "e3", from: "g1", fromPort: "yes", to: "a1", toPort: "in" }
  ]
};
assert.equal(evaluate(inter, 12 * 3600, 30, {}).motor.output, true);
assert.equal(evaluate(inter, 12 * 3600, 5, {}).motor.output, true);

// Automatizace smí nastavit signalní LED (board_rgb): adresa → barva.
const rgb = structuredClone(def);
rgb.blocks.push({
  id: "led1", kind: "board_rgb", name: "Signalní LED", appearance: "swatch", pinned: true, order: 5,
  pin: 48, r: 10, g: 20, b: 30, brightness: 100, rgbEffect: "solid", rgbBlinkMs: 500,
  pixelCount: 4, pixelIndex: 0, rgbAll: false, manual: true
});
rgb.blocks.push({
  id: "rr", kind: "rule", name: "Signál horko", appearance: "veta", pinned: true, order: 6, pin: -1, join: "and",
  graph: {
    nodes: [
      { id: "c1", kind: "cond", cardId: "temp1", op: "gt", value: 26, not: false, x: 0, y: 0 },
      { id: "g1", kind: "gate", join: "and", x: 200, y: 0 },
      { id: "a1", kind: "act", cardId: "led1", act: "rgb", r: 255, g: 0, b: 0, address: 2, rgbEffect: "solid", rgbBlinkMs: 500, rgbAll: false, x: 400, y: 0 }
    ],
    edges: [
      { id: "e1", from: "c1", fromPort: "out", to: "g1", toPort: "in" },
      { id: "e2", from: "g1", fromPort: "yes", to: "a1", toPort: "in" }
    ]
  }
});
assert.equal(validate(rgb), "");
const rgbHot = evaluate(rgb, 12 * 3600, 30, {});
assert.equal(rgbHot.led1.hex, "#ff0000");
assert.equal(rgbHot.led1.address, 2);
assert.equal(rgbHot.led1.r, 255);
const rgbCool = evaluate(rgb, 12 * 3600, 0, {});
assert.equal(rgbCool.led1.hex, "#0a141e");

// board_rgb jako jediný výstup není writable omyl — nesprávná akce projde jako rgb
const rgbBad = structuredClone(rgb);
rgbBad.blocks.find((b) => b.id === "rr").graph.nodes.find((n) => n.id === "a1").act = "rgb";
assert.equal(validate(rgbBad), "");

const aqua = {
  blocks: [
    { id: "w", kind: "pwm_curve", name: "Bílé", pin: 4, manual: false, manualValue: 0, points: [{ t: 0, v: 0 }, { t: 720, v: 100 }, { t: 1200, v: 100 }, { t: 1260, v: 0 }] },
    { id: "g", kind: "pwm_group", name: "Skupina", mode: "off", members: ["w"] }
  ]
};
const offMid = evaluate(aqua, 10 * 3600, 0, {});
assert.equal(offMid.w.out, 0);
assert.equal(offMid.w.manual, true);
aqua.blocks[1].mode = "scheduled";
const onMid = evaluate(aqua, 10 * 3600, 0, {});
assert.ok(onMid.w.out > 50);

assert.equal(shiftCurvePoints([{ t: 720, v: 100 }], -60)[0].t, 660);
const win = calculateAnalogDaylightWindow(new Date("2026-06-21T12:00:00"), 50, 15);
assert.ok(win.sunriseMinute < win.sunsetMinute);
aqua.blocks[1].daylight = true;
aqua.blocks[1].lat = 50;
aqua.blocks[1].lon = 15;
assert.equal(typeof pwmGroupDaylightShiftMinutes(aqua.blocks[1]), "number");
assert.equal(applyPwmGroupSchedulePreset(aqua, "g", "poledne"), "");
assert.ok(aqua.blocks[0].points.some((p) => p.v === 100));
assert.equal(validate(aqua), "");

// běžící časovač automatizace: karta automatizace i karta, kterou nastavuje, vidí, kolik zbývá
{
  const cfg = { blocks: [
    { id: "sw", kind: "digital_out", name: "Tlačítko", pin: 4, on: true, manual: true },
    { id: "lamp", kind: "digital_out", name: "Lampa", pin: 5, on: false },
    { id: "r1", kind: "rule", name: "Zpožděné světlo", graph: { nodes: [
      { id: "c", kind: "cond", cardId: "sw", op: "on" },
      { id: "g", kind: "gate", join: "ton", value: 10 },
      { id: "a", kind: "act", cardId: "lamp", act: "on" }],
    edges: [{ from: "c", to: "g" }, { from: "g", to: "a" }] } }] };
  const mem = {};
  let out = evaluate(cfg, 36000, 0, mem);
  out = evaluate(cfg, 36003, 3, mem);
  assert.deepEqual(out.r1.timer, { left: 7, total: 10, on: false, kind: "ton" });
  assert.deepEqual(out.lamp.timer, { left: 7, total: 10, on: false, kind: "ton", rule: "r1" });
  assert.equal(out.lamp.output, false);
  out = evaluate(cfg, 36011, 11, mem);
  assert.equal(out.r1.timer, undefined);
  assert.equal(out.lamp.output, true);
}

console.log("logic ok");

// rychlá křivka + posun + návrh od AI chatu
{
  const L = await import("./logic.mjs");
  assert.deepEqual(L.rampPoints(360, 480, 80, 1200, 1320), [{ t: 360, v: 0 }, { t: 480, v: 80 }, { t: 1200, v: 80 }, { t: 1320, v: 0 }]);
  assert.equal(L.rampPoints(480, 360, 80, 1200, 1320), null);
  assert.deepEqual(L.shiftPoints([{ t: 360, v: 0 }, { t: 1380, v: 50 }], 60), [{ t: 0, v: 50 }, { t: 420, v: 0 }]);
  assert.ok(L.aiParse("ahoj, kolik cm má nádrž?").error);
  assert.ok(L.aiParse("```json\n{bad\n```").error);
  const base = { blocks: [
    { id: "dist", kind: "sensor", source: "vl53l0x", name: "Vzdálenost", pin: 8, pin2: 9, metric: "value", mode: "cm", inMin: 100, inMax: 10 },
    { id: "pump", kind: "digital_out", name: "Čerpadlo", pin: 1, on: false }
  ] };
  const ans = "Tady je návrh:\n```json\n" + JSON.stringify({ plugo: 1,
    change: [{ id: "dist", set: { mode: "level", inMin: 60, name: "Hladina" } }],
    add: [{ ref: "n1", preset: "day-curve", name: "Modrá LED", pin: 11, set: { points: [["06:00", 0], ["08:00", 80], ["20:00", 80], ["22:00", 0]] } }],
    rules: [{ name: "Doplňování", sentence: { type: "range", src: "dist", target: "pump", dir: "low", value: 50, value2: 45, act: "on", maxMin: 10 } }]
  }) + "\n```\nHotovo.";
  const p = L.aiParse(ans);
  assert.ok(p.plan, p.error);
  const r = L.aiApply(base, p.plan, { placePins: () => "" });
  assert.ok(r.config, r.error);
  assert.equal(base.blocks.length, 2, "původní návrh se nemění");
  const cfg = r.config;
  assert.equal(cfg.blocks.find((b) => b.id === "dist").mode, "level");
  const led = cfg.blocks.find((b) => b.name === "Modrá LED");
  assert.deepEqual(led.points.map((x) => [x.t, x.v]), [[360, 0], [480, 80], [1200, 80], [1320, 0]]);
  const rule = cfg.blocks.find((b) => b.kind === "rule");
  assert.equal(rule.ux.sentence.value, 45);
  assert.equal(rule.ux.sentence.value2, 50);
  assert.equal(rule.ux.sentence.maxMin, 10);
  assert.ok(rule.graph.nodes.length > 0);
  assert.equal(L.validate(cfg), "");
  assert.ok(r.lines.length >= 3);
  { const w = L.aiApply(base, { rules: [{ name: "x", sentence: { type: "range", src: "nic", target: "pump" } }] }, {}); assert.ok(w.config && w.lines[0].startsWith("⚠️") && !w.config.blocks.some((b) => b.kind === "rule")); };
  assert.ok(L.aiApply(base, { add: [{ preset: "neexistuje" }] }, {}).error);
  const prompt = L.aiPrompt(base, "drž hladinu 45–50 cm", { board: "ESP32-S3", freePins: [4, 5] });
  assert.ok(prompt.includes("dist | sensor/vl53l0x | Vzdálenost") && prompt.includes("drž hladinu 45–50 cm") && prompt.includes("free pins: 4, 5"));
}

// AI: jedna podmínka, víc akcí = jedna automatizace
{
  const L = await import("./logic.mjs");
  const base = { blocks: [
    { id: "ph", kind: "sensor", source: "ph", name: "pH", pin: 4, metric: "value" },
    { id: "co2", kind: "digital_out", name: "CO2", pin: 5, on: true, manual: true },
    { id: "fan", kind: "digital_out", name: "Větrák", pin: 6, on: false, manual: true },
    { id: "led", kind: "pwm_curve", name: "LED", pin: 7, points: [{ t: 0, v: 90 }, { t: 1439, v: 90 }] }
  ] };
  const r = L.aiApply(base, { rules: [{ name: "Ochrana pH", sentence: { type: "threshold", src: "ph", op: "gt", value: 7.2, target: "co2", act: "off" },
    also: [{ target: "fan", act: "on", maxMin: 10 }, { target: "led", act: "pwm", level: 60 }] }] }, {});
  assert.ok(r.config, r.error);
  const rules = r.config.blocks.filter((b) => b.kind === "rule");
  assert.equal(rules.length, 1);
  assert.equal(rules[0].graph.nodes.filter((n) => n.kind === "act").length, 3);
  assert.ok(rules[0].ux.sentenceBak && !rules[0].ux.sentence);
  assert.ok(r.lines[0].includes("A také") && r.lines[0].includes("Větrák"));
  assert.equal(L.validate(r.config), "");
  const run = (phv) => L.evaluate(r.config, 720 * 60, 0, {}, { simValues: { ph: phv } });
  const hi = run(7.6), lo = run(7.0);
  assert.deepEqual([hi.co2.output, hi.fan.output, hi.led.out], [false, true, 60]);
  assert.deepEqual([lo.co2.output, lo.fan.output, lo.led.out], [true, false, 90], "po skončení podmínky se karty vrátí do normálu");
  // AI poslala stejnou podmínku jako víc automatizací → sloučí se do jedné
  const split = L.aiApply(base, { rules: [
    { name: "Ochrana pH – vypnout CO₂", sentence: { type: "threshold", src: "ph", op: "gt", value: 7.2, target: "co2", act: "off" } },
    { name: "Ochrana pH – zapnout větrák", sentence: { type: "threshold", src: "ph", op: "gt", value: 7.2, target: "fan", act: "on" } },
    { name: "Ochrana pH – světlo 60 %", sentence: { type: "threshold", src: "ph", op: "gt", value: 7.2, target: "led", act: "pwm", level: 60 } },
    { name: "Jiná", sentence: { type: "threshold", src: "ph", op: "lt", value: 6, target: "fan", act: "on" } }] }, {});
  assert.ok(split.config, split.error);
  const rs = split.config.blocks.filter((b) => b.kind === "rule");
  assert.deepEqual(rs.map((b) => b.name), ["Ochrana pH", "Jiná"]);
  assert.equal(rs[0].graph.nodes.filter((n) => n.kind === "act").length, 3);
  { const w = L.aiApply(base, { rules: [{ name: "x", sentence: { type: "threshold", src: "ph", target: "co2" }, also: [{ target: "nic" }] }] }, {});
    assert.ok(w.config, w.error); assert.ok(w.lines.some((l) => l.startsWith("⚠️") && l.includes("„nic“")));
    assert.equal(w.config.blocks.filter((b) => b.kind === "rule").length, 1); }
  { const w = L.aiApply(base, { rules: [{ name: "x", sentence: { type: "threshold", src: "ph", target: "nic", act: "off" }, also: [{ target: "fan", act: "on" }] }] }, {});
    assert.ok(w.config, w.error); const rr = w.config.blocks.find((b) => b.kind === "rule"); assert.ok(rr && rr.graph.nodes.some((n) => n.kind === "act" && n.cardId === "fan")); }
}

// AI: obsazený pin → placePins dá jiný a řádek to řekne; added vrací index v plánu
{
  const L = await import("./logic.mjs");
  const r = L.aiApply({ blocks: [{ id: "p", kind: "digital_out", name: "Čerpadlo", pin: 1 }] },
    { add: [{ ref: "n1", preset: "switch", name: "Větrák", pin: 1 }] }, { placePins: (b) => { if (b.pin === 1) b.pin = 2; return ""; } });
  assert.ok(r.config, r.error);
  assert.deepEqual(r.added.map((x) => x.i), [0]);
  assert.ok(r.lines[0].includes("GPIO 2") && r.lines[0].includes("GPIO 1, ten už má „Čerpadlo“"));
}
