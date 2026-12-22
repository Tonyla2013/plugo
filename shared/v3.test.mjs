// Testy funkcí ESP OS v3 (čidla, zapojení, verdikty, hledání I2C).
import assert from "node:assert/strict";
import { PRESETS, validate, evaluate, notifyText, watchProfile, pinRole, wiringFor, verdictFor, i2cSuggestions, isTempSource, SENSOR_SPECS } from "./logic.mjs";

const preset = (id) => JSON.parse(JSON.stringify(PRESETS.find((p) => p.id === id).block));
const cfg = (...blocks) => ({ blocks: blocks.map((b, i) => Object.assign({ id: "b" + i }, b)) });

// každá předvolba čidla musí projít validací sama o sobě
for (const p of PRESETS) {
  if (p.block.kind !== "sensor" && p.block.kind !== "binary_sensor") continue;
  assert.equal(validate(cfg(preset(p.id))), "", "předvolba " + p.id);
}

// BME280: I2C, tři metriky, jednotky z katalogu
const bme = preset("bme280-press");
assert.equal(pinRole(bme), "i2c");
assert.equal(watchProfile(bme).unit, "hPa");
assert.equal(isTempSource(preset("bme280-temp")), true);
assert.equal(isTempSource(bme), false);

// HX711 potřebuje dva různé piny a ty se nesmí s nikým sdílet
const hx = preset("hx711");
assert.equal(pinRole(hx), "dual");
assert.equal(validate(cfg(Object.assign(hx, { pin2: hx.pin }))), "„Váha“ potřebuje dva různé piny.");
const hx2 = preset("hx711");
const sw = { kind: "digital_out", name: "Relé", pin: hx2.pin2 };
assert.match(validate(cfg(hx2, sw)), /GPIO 16/);

// zapojení: I2C má 4 drátky a SDA ukazuje na zvolený pin
const w = wiringFor(Object.assign(preset("scd40-co2"), { pin: 8, pin2: 9 }));
assert.equal(w.wires.length, 4);
assert.equal(w.wires.find((x) => x.label === "SDA").toText, "GPIO 8");
assert.ok(wiringFor({ kind: "digital_out", pin: 5 }).wires.some((x) => x.toText === "GPIO 5"));

// verdikty
assert.equal(verdictFor(preset("scd40-co2"), 650).level, "ok");
assert.equal(verdictFor(preset("scd40-co2"), 1600).level, "bad");
assert.equal(verdictFor(Object.assign(preset("bme280-temp"), { place: "aquarium" }), 26).level, "ok");
assert.equal(verdictFor(Object.assign(preset("bme280-temp"), { place: "room" }), 26).level, "warn");
assert.equal(verdictFor(preset("soil"), 10).text, "Sucho — zalij");
assert.equal(verdictFor(preset("bme280-temp"), null), null);

// hledání I2C: známé adresy → předvolby, neznámé označí
const sug = i2cSuggestions([0x76, 0x3c, 0x5a], { blocks: [] });
assert.equal(sug[0].preset, "bme280-temp");
assert.equal(sug[1].preset, "oled");
assert.equal(sug[2].known, false);
assert.equal(i2cSuggestions([0x62], { blocks: [preset("scd40-co2")] })[0].already, true);

// každé čidlo v katalogu má zapojení a aspoň jednu metriku
for (const [k, s] of Object.entries(SENSOR_SPECS)) {
  assert.ok(s.wires && s.wires.length >= 2, k);
  assert.ok(Object.keys(s.metrics).length >= 1, k);
}

// zpráva: automatizace ji zapne, text se doplní
{
  const c = { blocks: [
    { id: "t", kind: "temperature", name: "Voda", source: "sim", pin: -1, offset: 100 },
    { id: "n", kind: "notify", name: "Alarm", pin: -1, service: "ntfy", target: "x", text: "Voda má {hodnota}" },
    { id: "r", kind: "rule", name: "Hlídej", pin: -1, join: "and", when: [{ id: "t", op: "gt", value: 50 }], reset: [], then: [{ id: "n", act: "on" }], else: [{ id: "n", act: "off" }] }
  ] };
  assert.equal(validate(c), "");
  const out = evaluate(c, 3600, 10, {});
  assert.equal(out.n.output, true);
  c.blocks[0].offset = 0;
  assert.equal(evaluate(c, 3600, 10, {}).n.output, false);
  assert.equal(notifyText(c.blocks[1], "31 °C", "12:00"), "Voda má 31 °C");
}

console.log("v3 ok");
