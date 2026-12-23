// Testy pohybu ESP OS v3.1 (servo, roleta, motory).
import assert from "node:assert/strict";
import * as L from "./logic.mjs";

const preset = (id) => JSON.parse(JSON.stringify(L.PRESETS.find((p) => p.id === id).block));
const cfg = (...blocks) => ({ blocks: blocks.map((b, i) => Object.assign({ id: "b" + i }, b)) });

/* ---------- Servo ---------- */
{
  const s = preset("servo");
  assert.equal(L.validate(cfg(s)), "", "předvolba servo");
  assert.equal(L.pinRole(s), "exclusive");
  // úhel ↔ %
  const b = { angleMin: 20, angleMax: 160 };
  assert.equal(L.servoAngle(b, 0), 20);
  assert.equal(L.servoAngle(b, 50), 90);
  assert.equal(L.servoPct(b, 160), 100);
  // nesmyslné meze se srovnají jako ve firmwaru
  const bad = cfg(Object.assign(preset("servo"), { angleMin: 170, angleMax: 10, usMin: 50, rangeDeg: 999 }));
  assert.equal(L.validate(bad), "");
  assert.equal(bad.blocks[0].angleMin, 10);
  assert.equal(bad.blocks[0].angleMax, 170);
  assert.equal(bad.blocks[0].usMin, 300);
  assert.equal(bad.blocks[0].rangeDeg, 360);
  // zapojení: 3 drátky, signál na zvoleném pinu, plus z 5 V
  const w = L.wiringFor(Object.assign(preset("servo"), { pin: 12 }));
  assert.equal(w.wires.length, 3);
  assert.ok(w.wires.some((x) => x.toText === "GPIO 12"));
  assert.ok(w.wires.some((x) => x.to === "5V"));

  // automatizace natočí servo; pohyb jede rychlostí 90 °/s
  const c = cfg(
    Object.assign(preset("servo"), { manualValue: 0, speed: 90 }),
    { kind: "binary_sensor", name: "Tlačítko", pin: 5 }
  );
  c.blocks.push({ id: "r", kind: "rule", name: "Otevři", ...ruleFromSentence({ type: "state", src: "b1", state: "on", target: "b0", act: "pwm", level: 100, holdMin: 0 }) });
  assert.equal(L.validate(c), "");
  const mem = {};
  const on = { simValues: { b1: 1 } };
  let out = L.evaluate(c, 0, 0, mem, on);
  assert.equal(out.b0.out, 0, "start v ruční poloze");
  out = L.evaluate(c, 0, 1, mem, on);
  assert.equal(out.b0.out, 50, "za 1 s ujede 90° z 180° = 50 %");
  assert.equal(out.b0.output, true, "jede");
  out = L.evaluate(c, 0, 3, mem, on);
  assert.equal(out.b0.out, 100);
  assert.equal(out.b0.output, false, "dojelo");
  // tlačítko puštěné → zpět na ruční polohu
  out = L.evaluate(c, 0, 10, mem, { simValues: { b1: 0 } });
  assert.equal(out.b0.out, 0);
  // věta pro laika ukazuje stupně
  assert.equal(L.sentenceText({ type: "state", src: "b1", state: "on", target: "b0", act: "pwm", level: 50 }, c), "Když Tlačítko hlásí „Zapnuto“, natoč Servo na 90°.");
}

/* ---------- Impulz (cvaknutí) ---------- */
{
  const p = preset("pulse");
  assert.equal(L.validate(cfg(p)), "", "předvolba impulz");
  assert.equal(L.isPulseOut(p), true);
  assert.equal(L.clampPulseMs(30), 100);
  assert.equal(L.clampPulseMs(999999), 60000);
  assert.equal(L.clampPulseMs(0), 0);
  // automatizace drží „zapni“ 10 s → cvakne jen jednou na začátku (0,5 s)
  const c = cfg(p, { kind: "binary_sensor", name: "Tlačítko", pin: 6 });
  c.blocks.push({ id: "r", kind: "rule", name: "Otevři", ...ruleFromSentence({ type: "state", src: "b1", state: "on", target: "b0", act: "on", holdMin: 0 }) });
  assert.equal(L.validate(c), "");
  const mem = {};
  const on = { simValues: { b1: 1 } };
  assert.equal(L.evaluate(c, 0, 0, mem, { simValues: { b1: 0 } }).b0.output, false);
  assert.equal(L.evaluate(c, 0, 1, mem, on).b0.output, true, "cvak");
  assert.equal(L.evaluate(c, 0, 1.3, mem, on).b0.output, true, "drží 0,5 s");
  assert.equal(L.evaluate(c, 0, 1.6, mem, on).b0.output, false, "pustilo");
  assert.equal(L.evaluate(c, 0, 5, mem, on).b0.output, false, "pořád platí, ale necvaká znovu");
  L.evaluate(c, 0, 6, mem, { simValues: { b1: 0 } });
  assert.equal(L.evaluate(c, 0, 7, mem, on).b0.output, true, "nová hrana = nové cvaknutí");
  assert.equal(L.sentenceText({ type: "state", src: "b1", state: "on", target: "b0", act: "on" }, c), "Když Tlačítko hlásí „Zapnuto“, cvakni Vrata.");
}

/* ---------- Roleta ---------- */
{
  const r = preset("cover");
  assert.equal(L.validate(cfg(r)), "", "předvolba roleta");
  assert.equal(L.pinRole(r), "dual");
  // stejný pin pro NAHORU i DOLŮ nejde, druhý pin nesmí kolidovat s jiným spínačem
  assert.match(L.validate(cfg(Object.assign(preset("cover"), { pin2: 10 }))), /dva různé piny/);
  assert.match(L.validate(cfg(preset("cover"), { kind: "digital_out", name: "Relé", pin: 11 })), /GPIO 11/);
  // zapojení: IN1 = NAHORU na pin, IN2 = DOLŮ na pin2
  const w = L.wiringFor(r);
  assert.ok(w.wires.some((x) => /NAHORU/.test(x.label) && x.toText === "GPIO 10"));
  assert.ok(w.wires.some((x) => /DOLŮ/.test(x.label) && x.toText === "GPIO 11"));
  // doba jízdy 20 s → za 5 s ujede 25 %
  const c = cfg(Object.assign(preset("cover"), { manualValue: 0 }));
  const mem = {};
  assert.equal(L.evaluate(c, 0, 0, mem, {}).b0.out, 0);
  c.blocks[0].manualValue = 100;
  assert.equal(L.evaluate(c, 0, 5, mem, {}).b0.out, 25);
  assert.equal(L.evaluate(c, 0, 5, mem, {}).b0.output, true, "jede");
  for (let t = 6; t < 30; t++) L.evaluate(c, 0, t, mem, {});
  assert.equal(L.evaluate(c, 0, 30, mem, {}).b0.out, 100);
  assert.equal(L.evaluate(c, 0, 31, mem, {}).b0.output, false, "dojela");
  // věty
  const t = (act, level) => L.sentenceText({ type: "time", start: 1200, end: 420, target: "b0", act, level }, c);
  assert.equal(t("off"), "Každý den od 20:00 do 07:00 zavři Roleta.");
  assert.equal(t("pwm", 40), "Každý den od 20:00 do 07:00 nastav Roleta na 40 %.");
  // doba jízdy se srovná do mezí firmwaru
  const bad = cfg(Object.assign(preset("cover"), { travel: 9999 }));
  L.validate(bad);
  assert.equal(bad.blocks[0].travel, 300);
}

/* ---------- Bzučák ---------- */
{
  const z = preset("buzzer");
  assert.equal(L.validate(cfg(z)), "", "předvolba bzučák");
  assert.equal(L.pinRole(z), "exclusive");
  const w = L.wiringFor(z);
  assert.equal(w.wires.length, 3);
  // jednorázové „píp píp“: automatizace drží 10 s → zahraje jednou (0,33 s)
  const c = cfg(Object.assign(preset("buzzer"), { mode: "pip2" }), { kind: "binary_sensor", name: "Tlačítko", pin: 6 });
  c.blocks.push({ id: "r", kind: "rule", name: "Zvonek", ...ruleFromSentence({ type: "state", src: "b1", state: "on", target: "b0", act: "on", holdMin: 0 }) });
  assert.equal(L.validate(c), "");
  const mem = {};
  const on = { simValues: { b1: 1 } };
  L.evaluate(c, 0, 0, mem, { simValues: { b1: 0 } });
  assert.equal(L.evaluate(c, 0, 1, mem, on).b0.output, true, "pípá");
  assert.equal(L.evaluate(c, 0, 1.2, mem, on).b0.output, true);
  assert.equal(L.evaluate(c, 0, 1.5, mem, on).b0.output, false, "dohrálo");
  assert.equal(L.evaluate(c, 0, 4, mem, on).b0.output, false, "znovu nepípá");
  assert.equal(L.sentenceText({ type: "state", src: "b1", state: "on", target: "b0", act: "on" }, c), "Když Tlačítko hlásí „Zapnuto“, spusť Bzučák (píp píp).");
  // poplach hraje, dokud automatizace platí
  c.blocks[0].mode = "alarm";
  const m2 = {};
  L.evaluate(c, 0, 0, m2, { simValues: { b1: 0 } });
  assert.equal(L.evaluate(c, 0, 1, m2, on).b0.output, true);
  assert.equal(L.evaluate(c, 0, 9, m2, on).b0.output, true, "pořád poplach");
  assert.equal(L.evaluate(c, 0, 10, m2, { simValues: { b1: 0 } }).b0.output, false, "ztichl");
  // nesmysly se srovnají
  const bad = cfg(Object.assign(preset("buzzer"), { mode: "xx", freq: 99999 }));
  L.validate(bad);
  assert.equal(bad.blocks[0].mode, "pip");
  assert.equal(bad.blocks[0].freq, 2700);
}

/* ---------- DC motor ---------- */
{
  const mo = preset("motor");
  assert.equal(L.validate(cfg(mo)), "", "předvolba motor");
  assert.equal(L.pinRole(mo), "dual");
  assert.ok(L.wiringFor(mo).wires.some((x) => x.label === "IN2" && x.toText === "GPIO 13"));
  assert.ok(L.wiringFor(Object.assign(preset("motor"), { mode: "pwmdir" })).wires.some((x) => x.label === "DIR"));
  // věta „roztoč dozadu na 60 %“ = level −60
  const c = cfg(Object.assign(preset("motor"), { travel: 2 }), { kind: "binary_sensor", name: "Tlačítko", pin: 6 });
  const sent = { type: "state", src: "b1", state: "on", target: "b0", act: "pwm", level: -60, holdMin: 0 };
  c.blocks.push({ id: "r", kind: "rule", name: "Couvej", ...ruleFromSentence(sent) });
  assert.equal(L.validate(c), "");
  assert.equal(L.sentenceText(sent, c), "Když Tlačítko hlásí „Zapnuto“, roztoč Motor dozadu na 60 %.");
  assert.equal(L.sentenceText(Object.assign({}, sent, { level: 40 }), c), "Když Tlačítko hlásí „Zapnuto“, roztoč Motor dopředu na 40 %.");
  assert.equal(L.sentenceText(Object.assign({}, sent, { act: "off" }), c), "Když Tlačítko hlásí „Zapnuto“, zastav Motor.");
  const mem = {};
  const on = { simValues: { b1: 1 } };
  L.evaluate(c, 0, 0, mem, { simValues: { b1: 0 } });
  assert.equal(L.evaluate(c, 0, 0.5, mem, on).b0.out, -25, "rozjezd 2 s na plno → za 0,5 s 25 %");
  for (let t = 1.5; t <= 3; t += 0.5) L.evaluate(c, 0, t, mem, on);
  assert.equal(L.evaluate(c, 0, 3.5, mem, on).b0.out, -60);
  // ruční „dopředu 60“: nejdřív zpomalí na 0, pak teprve dopředu
  c.blocks[0].manualValue = 60;
  assert.equal(L.evaluate(c, 0, 4, mem, { simValues: { b1: 0 } }).b0.out, -35);
  L.evaluate(c, 0, 4.5, mem, { simValues: { b1: 0 } });
  assert.equal(L.evaluate(c, 0, 5, mem, { simValues: { b1: 0 } }).b0.out, 0, "nejdřív zastaví, nepřeskočí rovnou dopředu");
  for (let t = 6; t <= 8; t += 0.5) L.evaluate(c, 0, t, mem, { simValues: { b1: 0 } });
  assert.equal(mem["mo:b0"].pos, 60);
  const bad = cfg(Object.assign(preset("motor"), { manualValue: -500, mode: "x", travel: 99 }));
  L.validate(bad);
  assert.deepEqual([bad.blocks[0].manualValue, bad.blocks[0].mode, bad.blocks[0].travel], [-100, "in1in2", 30]);
}

/* ---------- Krokový motor ---------- */
{
  const st = preset("stepper");
  assert.equal(L.validate(cfg(st)), "", "předvolba krokový motor");
  assert.deepEqual(L.extraPins(st), []);
  const full = Object.assign(preset("stepper"), { pin3: 17, pin4: 18 });
  assert.equal(L.validate(cfg(full)), "");
  assert.deepEqual(L.extraPins(full), [17, 18]);
  // koncák na pinu jiného prvku = chyba, stejný pin dvakrát = chyba
  assert.match(L.validate(cfg(Object.assign(preset("stepper"), { pin4: 18 }), { kind: "digital_out", name: "Relé", pin: 18 })), /GPIO 18/);
  assert.match(L.validate(cfg(Object.assign(preset("stepper"), { pin3: 15 }))), /dvakrát/);
  // zapojení: EN a koncák se objeví jen když jsou
  assert.equal(L.wiringFor(st).wires.length, 3);
  const w = L.wiringFor(full).wires;
  assert.ok(w.some((x) => /Koncák/.test(x.label) && x.toText === "GPIO 18"));
  assert.ok(w.some((x) => /EN/.test(x.label) && x.toText === "GPIO 17"));
  // rychlost: 800 kroků/s, dráha 3200 → 25 %/s
  const c = cfg(Object.assign(preset("stepper"), { manualValue: 0 }));
  const mem = {};
  L.evaluate(c, 0, 0, mem, {});
  c.blocks[0].manualValue = 50;
  assert.equal(L.evaluate(c, 0, 1, mem, {}).b0.out, 25);
  assert.equal(L.evaluate(c, 0, 2, mem, {}).b0.out, 50);
  // věty
  const t = (act, level) => L.sentenceText({ type: "time", start: 480, end: 600, target: "b0", act, level }, c);
  assert.equal(t("pwm", 40), "Každý den od 08:00 do 10:00 posuň Posuv na 40 %.");
  assert.equal(t("off"), "Každý den od 08:00 do 10:00 vrať Posuv na nulu.");
  // meze
  const bad = cfg(Object.assign(preset("stepper"), { stepCount: 1, speed: 1e9, accel: 0, relax: true }));
  L.validate(bad);
  assert.deepEqual([bad.blocks[0].stepCount, bad.blocks[0].speed, bad.blocks[0].accel, bad.blocks[0].relax], [10, 10000, 10, false], "relax bez EN nejde");
}

/* ---------- Otočný knoflík a čítač pulzů ---------- */
{
  const k = preset("encoder");
  assert.equal(L.validate(cfg(k)), "", "předvolba knoflík");
  assert.equal(L.pinRole(k), "dual");
  assert.deepEqual(L.extraPins(k), []);
  const kb = Object.assign(preset("encoder"), { pin3: 6 });
  assert.equal(L.validate(cfg(kb)), "");
  assert.match(L.validate(cfg(Object.assign(preset("encoder"), { pin3: 6 }), { kind: "digital_out", name: "Relé", pin: 6 })), /GPIO 6/);
  assert.ok(L.wiringFor(kb).wires.some((x) => /SW/.test(x.label) && x.toText === "GPIO 6"));
  // podmínky znají rozsah knoflíku
  const p = L.watchProfile(Object.assign(preset("encoder"), { inMin: 10, inMax: 30, scale: 2 }));
  assert.deepEqual([p.min, p.max, p.step], [10, 30, 2]);
  // knoflík jako vstup stmívače
  const dim = cfg(k, { kind: "pwm_map", name: "Lampa", pin: 9, freq: 5000, input: "b0", inMin: 0, inMax: 100, outMin: 0, outMax: 100 });
  assert.equal(L.validate(dim), "", "knoflík řídí stmívač");
  const bad = cfg(Object.assign(preset("encoder"), { v4: 3, scale: 0 }));
  L.validate(bad);
  assert.deepEqual([bad.blocks[0].v4, bad.blocks[0].scale], [4, 0.001]);

  const c = preset("counter");
  assert.equal(L.validate(cfg(c)), "", "předvolba čítač");
  assert.equal(L.pinRole(c), "exclusive");
  assert.equal(L.validate(cfg(preset("s0meter"))), "", "elektroměr");
  assert.equal(L.unitOf(preset("s0meter")), "/h");
  const cb = cfg(Object.assign(preset("counter"), { metric: "xx", scale: -5 }));
  L.validate(cb);
  assert.deepEqual([cb.blocks[0].metric, cb.blocks[0].scale], ["min", 0.001]);
}

function ruleFromSentence(s) {
  const r = L.applySentence({}, Object.assign(L.defaultSentence(s.type), s));
  return r;
}

console.log("motion ok");
