// Překlad stránky: slovník mění jen texty, kód zůstává stejný.
import assert from "node:assert/strict";
import vm from "node:vm";
import { scanJs, decode, encode, translatePage, czechTexts, missing } from "./i18n.mjs";
import { assemble, readSources } from "./page-build.mjs";

// řetězce, šablony, regulární výrazy, komentáře
const js = 'const a = "Zapnout"; const r = /"/g; // "komentář"\nconst t = `Teplota ${x} °C a ${`vnořená ${y}`} konec`; const b = 4 / 2 / 1; const c = \'Vlhkost \\\'%\\\'\';';
const vals = scanJs(js).map((t) => t.value);
assert.deepEqual(vals, ["Zapnout", "Teplota ", " °C a ", "vnořená ", "", " konec", "Vlhkost '%'"]);
assert.equal(decode("a\\nb\\u00e1\\x41\\\\"), "a\nbáA\\");
assert.equal(encode('a"b\n', '"'), 'a\\"b\\n');
assert.equal(encode("x`${y}", "`"), "x\\`\\${y}");
assert.equal(encode("</script>", '"'), "<\\/script>");

// mini stránka
const page = '<html lang="cs"><head><title>Ovládání</title><meta name="d" content="Popis stránky"></head><body><script>\n' +
  'const msg = "Teplota vody"; const raw = "pwm_curve"; const k = `Je ${n} °C — zapni čerpadlo`; if (s === "Čidla") f("Čidla");\n</script></body></html>';
const dict = { "Ovládání": "Control", "Popis stránky": 'Page "description"', "Teplota vody": 'Water "temp"', "Je ": "It is ", " °C — zapni čerpadlo": " °C — start the pump", "Čidla": "Sensors" };
const en = translatePage(page, dict);
assert.ok(en.startsWith('<html lang="en">'));
assert.ok(en.includes("<title>Control</title>"));
assert.ok(en.includes('content="Page &quot;description&quot;"'));
assert.ok(en.includes('const msg = "Water \\"temp\\"";'));
assert.ok(en.includes('"pwm_curve"'), "kód zůstává");
assert.ok(en.includes("`It is ${n} °C — start the pump`"));
assert.ok(en.includes('s === "Sensors") f("Sensors")'), "porovnání se přeloží na obou stranách stejně");
assert.deepEqual(czechTexts(page).sort(), ["Je ", "Ovládání", "Popis stránky", "Teplota vody", " °C — zapni čerpadlo", "Čidla"].sort());
assert.deepEqual(missing(page, { ...dict, "Čidla": null }), []);
assert.deepEqual(missing(page, { ...dict, "Je ": "" }), ["Je "]);

// skutečná stránka: s prázdným slovníkem stejná jako česká, s částečným jde spustit (syntaxe)
const src = readSources();
const cs = assemble({ ...src, mode: "demo", variant: "full" });
assert.ok(cs.includes('const LANG = "cs";'));
const same = assemble({ ...src, mode: "demo", variant: "full", lang: "en", dict: {} });
assert.equal(same, cs.replace('<html lang="cs">', '<html lang="en">').replace('const LANG = "cs";', 'const LANG = "en";'));
const texts = czechTexts(cs);
assert.ok(texts.length > 1500, "najde české texty: " + texts.length);
const fake = Object.fromEntries(texts.map((t) => [t, "«" + t + "»"]));
for (const variant of ["full", "lite"]) {
  const p = assemble({ ...src, mode: "demo", variant, lang: "en", dict: fake });
  const code = p.slice(p.indexOf("<script>") + 8, p.lastIndexOf("</script>"));
  new vm.Script(code); // přeložená stránka je platný JavaScript
  assert.ok(p.includes("«Teplota vody»") || variant === "lite");
}
console.log("i18n OK —", texts.length, "textů");
