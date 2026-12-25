// v3.4: plná a ořezaná stránka ze stejné šablony.
import assert from "node:assert/strict";
import zlib from "node:zlib";
import { assemble, readSources, toLite, WEB_URL } from "./page-build.mjs";

const src = readSources();
const full = assemble({ ...src, mode: "device", variant: "full" });
const lite = assemble({ ...src, mode: "device", variant: "lite" });
const gz = (s) => zlib.gzipSync(s, { level: 9 }).length;

assert.ok(!full.includes("/*__LOGIC__*/") && !full.includes("__ESP_OS_MODE__") && !full.includes("__ESP_OS_VARIANT__"));
assert.ok(full.includes('const LITE = "full" === "lite"'));
assert.ok(lite.includes('const LITE = "lite" === "lite"'));
assert.ok(full.includes("const GUIDE_EXAMPLES = [\n"), "plná verze má příklady");
assert.ok(lite.includes("const GUIDE_EXAMPLES = [];"), "ořezaná je nemá");
assert.ok(lite.includes('function wiringSvg() { return ""; }'));
assert.ok(!/\/\*@rich\*\//.test(lite) && !/@end\*\//.test(lite), "žádné zbylé značky");
assert.ok(gz(lite) < gz(full), "ořezaná je menší");
// bubliny: jedna věta + odkaz
const help = lite.match(/\n  "analog": \{ t: "[^"]*", b: "((?:[^"\\]|\\.)*)" \}/);
assert.ok(help && help[1].includes(WEB_URL) && help[1].length < 520);
// stránky jdou spustit (syntaxe skriptu)
for (const page of [full, lite]) {
  const js = page.split("<script>").slice(1).map((x) => x.split("</script>")[0]).join("\n;\n");
  assert.doesNotThrow(() => new Function(js), "skript ve stránce je platný JS");
}
// CRLF (checkout s core.autocrlf=true): stejný výsledek jako s LF
{
  const lf = (s) => s.replace(/\r\n/g, "\n");
  const crlf = (s) => lf(s).replace(/\n/g, "\r\n");
  const srcLF = { template: lf(src.template), logic: lf(src.logic) };
  const srcCRLF = { template: crlf(src.template), logic: crlf(src.logic) };
  for (const variant of ["full", "lite"]) {
    const a = assemble({ ...srcLF, mode: "device", variant });
    const b = assemble({ ...srcCRLF, mode: "device", variant });
    assert.ok(!b.includes("\r"), "v " + variant + " nezbyl CR");
    assert.equal(b, a, variant + ": CRLF dá stejnou stránku jako LF");
  }
  assert.equal(toLite(crlf(full)), toLite(full), "toLite snese CRLF");
}
// neuzavřená značka se pozná
assert.throws(() => toLite("x /*@rich*/ y"));
console.log("stranka ok (plna " + gz(full) + " B, orezana " + gz(lite) + " B gzip)");
