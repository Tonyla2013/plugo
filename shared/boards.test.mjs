// v3.2: profily desek — piny, jen-vstupní piny, analog, barevná LED, přechod mezi deskami.
import assert from "node:assert/strict";
import { BOARDS, setBoard, validate, pinsInvalidFor, assignPins, USABLE, BOARD_RGB_PIN as RGB0, pinListText, currentBoard } from "./logic.mjs";
import * as L from "./logic.mjs";

const cfg = (board, blocks) => ({ board, wifi: { ssid: "", password: "" }, blocks, rules: [] });
const relay = (id, pin) => ({ id, kind: "digital_out", name: "Relé " + id, pin, appearance: "vypinac" });

// tabulky odpovídají firmware/src/board.cpp
const cpp = (await import("node:fs")).readFileSync(new URL("../firmware/src/board.cpp", import.meta.url), "utf8");
for (const [id, b] of Object.entries(BOARDS)) {
  const sect = cpp.split('kId = "' + id + '"')[1].split("#elif")[0].split("#else")[0];
  const arr = (name) => JSON.parse("[" + sect.split(name + "[] = {")[1].split("}")[0] + "]").filter((p) => p >= 0);
  assert.deepEqual(arr("kPins"), b.pins, id + " piny");
  assert.deepEqual(arr("kInputOnly"), b.inputOnly, id + " jen vstup");
  assert.deepEqual(arr("kRgb"), b.rgb, id + " RGB");
  for (const p of b.analog) assert.ok(arr("kAnalog").includes(p), id + " analog " + p);
  for (const p of [...b.inputOnly, ...b.analog, ...b.i2c]) assert.ok(b.pins.includes(p) || !b.pins.length, id + " pin " + p + " v seznamu");
}

// S3 je výchozí
assert.equal(validate(cfg(undefined, [relay("a", 4)])), "");
assert.equal(currentBoard().name, "ESP32-S3");
assert.equal(L.BOARD_RGB_PIN, 48);

// klasické ESP32: GPIO 1 nejde, 34 jen vstup
assert.match(validate(cfg("esp32", [relay("a", 1)])), /nelze použít/);
assert.match(validate(cfg("esp32", [relay("a", 34)])), /umí jen vstup/);
assert.equal(validate(cfg("esp32", [{ id: "b", kind: "binary_sensor", name: "Tlačítko", pin: 34, appearance: "kontrolka" }])), "");
assert.equal(validate(cfg("esp32", [relay("a", 23)])), "");
assert.equal(L.BOARD_RGB_PIN, -1);
assert.match(validate(cfg("esp32", [{ id: "r", kind: "board_rgb", name: "LED", pin: 48 }])), /nemá barevnou LED/);

// analog: půdní čidlo na C3 jen na GPIO 0–4
const soil = (pin) => ({ id: "s", kind: "sensor", source: "soil", name: "Půda", pin, appearance: "cislo" });
assert.match(validate(cfg("esp32c3", [soil(7)])), /měří napětí/);
assert.equal(validate(cfg("esp32c3", [soil(3)])), "");
assert.equal(validate(cfg("esp32c3", [{ id: "r", kind: "board_rgb", name: "LED", pin: 48 }])), "");
assert.equal(L.BOARD_RGB_PIN, 8);

// přechod S3 → C3: GPIO 40 nejde, přidělí se jiný
setBoard("esp32s3");
const c = cfg("esp32s3", [relay("a", 40), relay("b", 4)]);
setBoard("esp32c3");
const bad = pinsInvalidFor(c, "esp32c3");
assert.equal(bad.length, 1);
assert.equal(assignPins(c, bad[0].block), "");
assert.ok(BOARDS.esp32c3.pins.includes(c.blocks[0].pin) && c.blocks[0].pin !== 4);
c.board = "esp32c3";
assert.equal(validate(c), "");

// výchozí pin nového relé na ESP32 nesmí být jen-vstupní
setBoard("esp32");
const full = cfg("esp32", BOARDS.esp32.pins.filter((p) => p < 34).map((p, i) => relay("x" + i, p)).slice(0, 18));
const nw = relay("n", -1);
const e = assignPins(full, nw);
assert.ok(e === "" ? !BOARDS.esp32.inputOnly.includes(nw.pin) : /Nezbývá/.test(e));

assert.equal(pinListText([1, 2, 3, 5, 7, 8]), "1–3, 5, 7, 8");
setBoard("esp32s3");
assert.deepEqual(USABLE, BOARDS.esp32s3.pins);
console.log("desky ok");
