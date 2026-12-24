// Testy funkcí ESP OS v3 (čidla, zapojení, verdikty, hledání I2C).
import assert from "node:assert/strict";
import { PRESETS, validate, evaluate, notifyText, watchProfile, pinRole, wiringFor, verdictFor, i2cSuggestions, isTempSource, SENSOR_SPECS, normBleAddr, needsPin, REMOTE_RE } from "./logic.mjs";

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
  if (s.bus !== "ble" && s.bus !== "espnow") assert.ok(s.wires && s.wires.length >= 2, k);  // BLE je bezdrátové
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

// recepty: každý jde použít na prázdný i výchozí návrh a projde validací
import("./logic.mjs").then(async (L) => {
  const def = JSON.parse((await import("node:fs")).readFileSync(new URL("./default.json", import.meta.url), "utf8"));
  for (const r of L.RECIPES) {
    for (const base of [{ blocks: [] }, JSON.parse(JSON.stringify(def))]) {
      const c = JSON.parse(JSON.stringify(base));
      const ans = L.recipeDefaults(r);
      for (const q of r.ask) if (q.type === "bool") ans[q.key] = true;
      const res = L.applyRecipe(c, r, ans);
      assert.equal(res.error, "", r.id + ": " + res.error);
      assert.ok(res.added.length + res.reused.length >= 1, r.id);
      assert.equal(L.validate(c), "", r.id);
      for (const rid of res.rules) {
        const rule = c.blocks.find((b) => b.id === rid);
        assert.equal(L.sentenceProblem(rule.ux.sentence, c), "", r.id + " věta");
        assert.ok(L.sentenceText(rule.ux.sentence, c).length > 10);
      }
    }
  }
  // chování: zalévání = hystereze + pojistka max. doby běhu
  {
    const c = { blocks: [] };
    const res = L.applyRecipe(c, L.RECIPES.find((r) => r.id === "watering"), { dry: 30, wet: 55, max: 1 });
    assert.equal(res.error, "");
    const soil = c.blocks.find((b) => b.source === "soil");
    const pump = c.blocks.find((b) => b.name === "Čerpadlo");
    const mem = {};
    // vlastní mini-smyčka: přepiš blockReading přes simulovanou hodnotu čidla
    const sim = (val, t) => L.evaluate(c, 3600, t, mem, { simValues: { [soil.id]: val } })[pump.id].output;
    assert.equal(sim(50, 0), false, "vlhko → nečerpat");
    assert.equal(sim(20, 1), true, "sucho → čerpat");
    assert.equal(sim(40, 20), true, "mezi mezemi → čerpat dál");
    assert.equal(sim(40, 70), false, "po minutě pojistka vypne");
    assert.equal(sim(60, 80), false, "mokro → nečerpat");
  }
  // chování: světlo při pohybu drží ještě 2 minuty
  {
    const c = { blocks: [] };
    L.applyRecipe(c, L.RECIPES.find((r) => r.id === "motion"), { hold: 2 });
    const pir = c.blocks.find((b) => b.source === "pir");
    const light = c.blocks.find((b) => b.name === "Světlo");
    const mem = {};
    const at = (on, t) => L.evaluate(c, 3600, t, mem, { simValues: { [pir.id]: on } })[light.id].output;
    assert.equal(at(false, 0), false);
    assert.equal(at(true, 1), true);
    assert.equal(at(false, 60), true, "ještě svítí");
    assert.equal(at(false, 150), true, "1,5 min po pohybu ještě svítí");
    assert.equal(at(false, 181), false, "2 min po posledním pohybu zhasne");
  }
  // věta „podle hodin“
  {
    const c = { blocks: [] };
    L.applyRecipe(c, L.RECIPES.find((r) => r.id === "timer"), { name: "Lampa", start: 420, end: 1260 });
    const lamp = c.blocks.find((b) => b.name === "Lampa");
    assert.equal(L.evaluate(c, 8 * 3600, 0, {})[lamp.id].output, true);
    assert.equal(L.evaluate(c, 22 * 3600, 0, {})[lamp.id].output, false);
  }
  // QR: krátká adresa = verze 2; moc dlouhý text = null
  {
    const q = L.qrMatrix("http://192.168.4.1/");
    assert.equal(q.size, 25);
    assert.equal(L.qrMatrix("x".repeat(400)), null);
    assert.ok(L.qrSvg("http://192.168.4.1/").startsWith("<svg"));
  }
  // sdílení: hesla a adresy zpráv neodejdou, při načtení zůstanou moje
  {
    const mine = { version: 1, wifi: { ssid: "Doma", password: "tajne" }, mqtt: { host: "x", password: "p" }, blocks: [] };
    L.applyRecipe(mine, L.RECIPES.find((r) => r.id === "leak"), {});
    const msg = mine.blocks.find((b) => b.kind === "notify");
    msg.target = "moje-tema"; msg.token = "tok";
    const shared = L.shareableConfig(mine);
    assert.equal(shared.wifi, undefined);
    assert.equal(shared.mqtt, undefined);
    assert.equal(shared.blocks.find((b) => b.kind === "notify").target, "");
    assert.ok(!JSON.stringify(shared).includes("tajne"));
    const res = L.importConfig(mine, shared);
    assert.equal(res.error, "");
    assert.equal(res.config.wifi.password, "tajne");
    assert.equal(res.config.blocks.find((b) => b.kind === "notify").target, "moje-tema");
    assert.ok(L.importConfig(mine, { foo: 1 }).error);
  }
  {
    const c = { blocks: [] };
    const res = L.applyRecipe(c, L.RECIPES.find((r) => r.id === "leak"), {});
    const rule = c.blocks.find((b) => b.id === res.rules[0]);
    assert.ok(!L.sentenceText(rule.ux.sentence, c).includes("nech to"), "zpráva bez dosvitu");
  }
  console.log("recepty ok");
});

console.log("v3 ok");

// Bluetooth teploměr: adresa se srovná do tvaru A4:C1:38:…, S2 Bluetooth nemá
{
  assert.equal(normBleAddr("a4c1385d210f"), "A4:C1:38:5D:21:0F");
  assert.equal(normBleAddr("A4-C1-38-5D-21-0F"), "A4:C1:38:5D:21:0F");
  assert.equal(normBleAddr("A4:C1:38"), null);
  const c = { board: "esp32c3", blocks: [{ ...preset("ble-temp"), id: "b", bleAddr: "a4:c1:38:5d:21:0f" }] };
  assert.equal(validate(c), "");
  assert.equal(c.blocks[0].bleAddr, "A4:C1:38:5D:21:0F");
  assert.equal(isTempSource(c.blocks[0]), true);
  assert.equal(needsPin(c.blocks[0]), false);
  c.board = "esp32s2";
  assert.ok(/nemá Bluetooth/.test(validate(c)));
}
console.log("ble ok");

// ESP-NOW: karta z jiné desky — MAC se srovná na velká písmena, id zůstane; nepotřebuje pin
{
  const c = { board: "esp32", espnow: { share: 1, name: "Skleník — dlouhé jméno přes limit", group: "" },
    blocks: [{ ...preset("espnow-remote"), id: "r", remote: "7c:df:a1:3b:90:14/tVenku" }] };
  assert.equal(validate(c), "");
  assert.equal(c.blocks[0].remote, "7C:DF:A1:3B:90:14/tVenku");
  assert.equal(c.espnow.share, true);
  assert.equal(c.espnow.name.length, 23);
  assert.equal(needsPin(c.blocks[0]), false);
  assert.equal(isTempSource(c.blocks[0]), true);
  c.blocks[0].remote = "7C:DF:A1:3B:90/x";
  assert.ok(/Najít/.test(validate(c)));
  assert.ok(REMOTE_RE.test("7C:DF:A1:3B:90:14/a"));
}
console.log("espnow ok");
