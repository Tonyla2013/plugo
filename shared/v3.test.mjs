// Testy funkcí ESP OS v3 (čidla, zapojení, verdikty, hledání I2C).
import assert from "node:assert/strict";
import { PRESETS, validate, evaluate, notifyText, watchProfile, pinRole, wiringFor, verdictFor, i2cSuggestions, isTempSource, SENSOR_SPECS, normBleAddr, needsPin, REMOTE_RE, logBudgetBytes, boardHasBle, bleNeedsVariant } from "./logic.mjs";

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
  const c = { board: "esp32c3", storage: "ble", blocks: [{ ...preset("ble-temp"), id: "b", bleAddr: "a4:c1:38:5d:21:0f" }] };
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

// rozdělení „víc místa“ (bez zálohy programu): víc místa pro záznamy, neznámá hodnota se zahodí
{
  assert.ok(logBudgetBytes("esp32", "noota") > 10 * logBudgetBytes("esp32"));
  assert.ok(logBudgetBytes("esp32s3", "noota") > 2 * logBudgetBytes("esp32s3"));
  const c = { board: "esp32", storage: "jinak", blocks: [] };
  assert.equal(validate(c), "");
  assert.equal("storage" in c, false);
  c.storage = "noota";
  assert.equal(validate(c), "");
  assert.equal(c.storage, "noota");
  // varianta s Bluetooth: jen ESP32 a C3, úložiště mezi „se zálohou“ a „víc místa“
  assert.ok(logBudgetBytes("esp32c3", "ble") > logBudgetBytes("esp32c3") && logBudgetBytes("esp32c3", "ble") < logBudgetBytes("esp32c3", "noota"));
  assert.equal(logBudgetBytes("esp32s3", "ble"), logBudgetBytes("esp32s3"));
  const ble = { kind: "sensor", id: "b1", name: "Teplota BLE", source: "ble", metric: "temp", bleAddr: "", pin: -1 };
  const e = { board: "esp32c3", blocks: [{ ...ble }] };
  assert.match(validate(e), /S Bluetooth/);
  e.storage = "ble";
  assert.equal(validate(e), "");
  assert.equal(e.storage, "ble");
  const s3 = { board: "esp32s3", storage: "ble", blocks: [{ ...ble }] };
  assert.equal(validate(s3), "");
  assert.equal("storage" in s3, false);  // S3 variantu nepotřebuje — Bluetooth má vždy
  assert.match(validate({ board: "esp32s2", blocks: [{ ...ble }] }), /nemá Bluetooth/);
  assert.equal(boardHasBle("esp32c3", "ble"), true);
  assert.equal(boardHasBle("esp32c3"), false);
  assert.equal(boardHasBle("esp32s3"), true);
  assert.equal(bleNeedsVariant("esp32c3"), true);
  // klasické ESP32: firmware s Bluetooth se zatím nevejde vůbec
  assert.equal(boardHasBle("esp32", "ble"), false);
  assert.match(validate({ board: "esp32", storage: "ble", blocks: [{ ...ble }] }), /klasickém ESP32/);
  assert.equal(bleNeedsVariant("esp32s3"), false);
}
console.log("storage ok");

// návrh displeje OLED: čas, datum, hodnota karty — pozice v bodech, velikost 1–4
{
  const c = cfg(preset("oled"), { kind: "temperature", name: "Venku", pin: 4 });
  c.blocks[0].layout = { items: [{ type: "time", x: 4, y: 12, size: 4 }, { type: "date", x: 30, y: 52, size: 1, year: true }, { type: "value", id: "b1", x: 0, y: 0, size: 2 }] };
  assert.equal(validate(c), "");
  c.blocks[0].layout.items[0].size = 5;
  assert.ok(/1 až 4/.test(validate(c)));
  c.blocks[0].layout.items[0].size = 4;
  c.blocks[0].layout.items[2].id = "nic";
  assert.ok(/neexistuje/.test(validate(c)));
  c.blocks[0].layout.items[2].id = "b1";
  c.blocks[0].layout.items[1].x = 128;
  assert.ok(/128 × 64/.test(validate(c)));
}
console.log("oled design ok");

// Spínač „vypnout sám po“: odpočet od zapnutí, pak drží vypnuto, dokud se znovu nezapne
{
  const { clampAutoOffSec } = await import("./logic.mjs");
  assert.equal(clampAutoOffSec(0), 0);
  assert.equal(clampAutoOffSec(-5), 0);
  assert.equal(clampAutoOffSec(999999), 86400);
  const c = cfg({ kind: "digital_out", name: "Závlaha", pin: 5, on: true, autoOffSec: 5 });
  assert.equal(validate(c), "");
  const mem = {};
  let o = evaluate(c, 0, 0, mem).b0;
  assert.equal(o.output, true);
  assert.equal(o.offIn, 5);
  assert.equal(evaluate(c, 0, 3, mem).b0.offIn, 2);
  o = evaluate(c, 0, 5, mem).b0;
  assert.equal(o.output, false);
  assert.equal(o.offs, 1);
  assert.equal(evaluate(c, 0, 60, mem).b0.output, false, "drží vypnuto, i když je pořád „zapnuto“");
  c.blocks[0].on = false;
  assert.equal(evaluate(c, 0, 61, mem).b0.output, false);
  c.blocks[0].on = true;
  o = evaluate(c, 0, 62, mem).b0;
  assert.equal(o.output, true, "nové zapnutí = nový odpočet");
  assert.equal(o.offIn, 5);
  // bez volby se nic nemění
  const plain = cfg({ kind: "digital_out", name: "Světlo", pin: 5, on: true });
  assert.equal(evaluate(plain, 0, 99999, {}).b0.output, true);
  console.log("auto off ok");
}

// dálkoměr: kalibrace „odkud kam“ (shodně s distanceFill ve firmwaru)
{
  const { distanceValue, normalizeDistance, isDistanceSensor } = await import("./logic.mjs");
  const l0 = preset("vl53l0x");
  assert.equal(isDistanceSensor(l0), true);
  assert.equal(isDistanceSensor(preset("bh1750")), false);
  normalizeDistance(l0);
  assert.equal(l0.mode, "cm");
  assert.equal(distanceValue(35.5, l0), 35.5);
  assert.equal(watchProfile(l0).unit, "cm");
  // výška nad dnem: čidlo 80 cm nade dnem, hladina 30 cm pod čidlem → 50 cm
  const lvl = Object.assign(preset("hcsr04"), { mode: "level", inMin: 80 });
  normalizeDistance(lvl);
  assert.equal(distanceValue(30, lvl), 50);
  assert.equal(distanceValue(95, lvl), 0, "pod dnem nejde do minusu");
  assert.equal(watchProfile(lvl).label, "Výška");
  // naplnění: prázdné 100 cm, plné 10 cm
  const pct = Object.assign(preset("vl53l0x"), { mode: "pct", inMin: 100, inMax: 10 });
  normalizeDistance(pct);
  assert.equal(distanceValue(100, pct), 0);
  assert.equal(distanceValue(10, pct), 100);
  assert.equal(distanceValue(55, pct), 50);
  assert.equal(distanceValue(5, pct), 100, "nad plnou se ořízne");
  assert.equal(watchProfile(pct).unit, "%");
  // obráceně (0 % blízko, 100 % daleko) taky funguje; splývající body = neplatné
  assert.equal(distanceValue(55, Object.assign({}, pct, { inMin: 10, inMax: 100 })), 50);
  assert.ok(Number.isNaN(distanceValue(50, Object.assign({}, pct, { inMax: 100.2 }))));
  // nesmysly se opraví a návrh projde validací
  const bad = Object.assign(preset("vl53l0x"), { mode: "xyz", inMin: -5, inMax: 5000, offset: 99 });
  assert.equal(validate(cfg(bad)), "");
  normalizeDistance(bad);
  assert.equal(bad.mode, "cm");
  assert.equal(bad.inMin, 0);
  assert.equal(bad.inMax, 1000);
  assert.equal(bad.offset, 50);
  console.log("dalkomer ok");
}

// ---- Spínání a časová relé (věty: impulz, přepínač, cyklovač, zpoždění, okno, hlídač) ----
{
  const L = await import("./logic.mjs");
  const P = (id) => JSON.parse(JSON.stringify(L.PRESETS.find((p) => p.id === id).block));
  const run = (type, patch, inputs) => {
    const btn = Object.assign(P("button"), { id: "btn", pin: 4 });
    const lux = Object.assign(P("bh1750"), { id: "lux" });
    const rel = Object.assign(P("switch"), { id: "rel", pin: 5 });
    const rule = { id: "r1", kind: "rule", name: "R", appearance: "veta", pin: -1 };
    L.applySentence(rule, Object.assign(L.defaultSentence(type), { target: "rel", src: patch.src || "btn" }, patch));
    const c = { board: "esp32s3", blocks: [btn, lux, rel, rule] };
    assert.equal(L.validate(c), "", type);
    assert.equal(L.sentenceProblem(rule.ux.sentence, c), "", type);
    const mem = {};
    return inputs.map((v, t) => {
      const out = L.evaluate(c, 43200 + t, t, mem, { simValues: v === null ? {} : { [patch.src || "btn"]: v } });
      return out.rel && out.rel.output ? 1 : 0;
    }).join("");
  };
  assert.equal(run("pulse", { pulseSec: 3 }, [0, 1, 1, 1, 1, 1, 1, 0, 0, 1, 0, 0, 0, 0]), "01110000011100", "impulz má pevnou délku");
  assert.equal(run("toggle", {}, [0, 1, 0, 0, 1, 0, 1, 1, 0]), "011100111", "každý stisk přepne");
  assert.equal(run("cycle", { onSec: 2, offSec: 3 }, Array(12).fill(null)), "110001100011", "cyklovač 2 s / 3 s");
  assert.equal(run("state", { holdMin: 0, delaySec: 3 }, [0, 1, 1, 1, 1, 1, 0, 1, 1, 0]), "0000110000", "zpožděné zapnutí");
  assert.equal(run("threshold", { src: "lux", op: "lt", value: 50, delaySec: 3 }, [100, 10, 10, 10, 10, 100, 10, 10]), "00001000", "soumrak čeká");
  assert.equal(run("window", { src: "lux", value: 20, value2: 80, dir: "in" }, [10, 30, 79, 81, 50]), "01101");
  assert.equal(run("window", { src: "lux", value: 20, value2: 80, dir: "out" }, [10, 30, 79, 81, 50]), "10010");
  // hlídač: podmínka „lost“ projde validací a graf má zpoždění
  run("lost", { src: "lux", delaySec: 30 }, [null]);
  const g = L.sentenceToGraph(Object.assign(L.defaultSentence("lost"), { src: "lux", target: "rel" }));
  assert.ok(g.nodes.some((n) => n.kind === "cond" && n.op === "lost"));
  assert.ok(g.nodes.some((n) => n.kind === "gate" && n.join === "ton" && n.value === 30));
  assert.equal(L.fmtDur(90), "1,5 min");
  assert.equal(L.fmtDur(7200), "2 h");
  assert.equal(L.fmtDur(45), "45 s");
  console.log("casova rele ok");
}

// ---- hledání I2C: 0x23 = BH1750, „už máš“ u OLED, obsazená adresa nenabízí druhé čidlo ----
{
  const mine = i2cSuggestions([0x23, 0x3c, 0x44], { blocks: [preset("bh1750"), preset("oled"), preset("sht31-temp")] });
  assert.deepEqual(mine.map((r) => r.preset + (r.already ? "!" : "")), ["bh1750!", "oled!", "sht31-temp!"]);
  const fresh = i2cSuggestions([0x23], { blocks: [] });
  assert.deepEqual(fresh.map((r) => r.preset), ["bh1750", "pcf8574"]);
  assert.ok(fresh.every((r) => r.maybe));
  assert.equal(i2cSuggestions([0x3c], { blocks: [] })[0].maybe, undefined);
  console.log("i2c hledani ok");
}

// ---- věta ↔ bloky tam i zpět ----
{
  const L = await import("./logic.mjs");
  const rule = { id: "r1", kind: "rule", name: "R" };
  L.applySentence(rule, Object.assign(L.defaultSentence("toggle"), { src: "a", target: "b" }));
  const before = JSON.stringify(rule.graph);
  assert.ok(L.sentenceToBlocks(rule));
  assert.ok(!rule.ux.sentence);
  assert.equal(L.blocksBackState(rule), "same");
  rule.graph.nodes[0].x += 50;                      // posun bloku = žádná změna
  assert.equal(L.blocksBackState(rule), "same");
  rule.graph.nodes[1].join = "tp";                  // skutečná úprava
  assert.equal(L.blocksBackState(rule), "changed");
  assert.ok(L.blocksToSentence(rule));
  assert.equal(rule.ux.sentence.type, "toggle");
  assert.ok(!rule.ux.sentenceBak && !rule.ux.graphSig);
  assert.equal(rule.graph.nodes.map((n) => n.join || n.kind).join(), JSON.parse(before).nodes.map((n) => n.join || n.kind).join());
  assert.equal(L.blocksBackState(rule), "");
  assert.ok(JSON.stringify(Object.assign({}, rule.ux, { sentenceBak: rule.ux.sentence, graphSig: "abcdefg" })).length < 700, "ux se vejde do firmwaru");
  console.log("veta-bloky ok");
}
