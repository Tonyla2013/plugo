/* v3.4 — SESTAVENÍ STRÁNKY: plná a ořezaná verze
 * Z jedné šablony (firmware/web/template.html) + logiky (shared/logic.mjs) vzniká:
 *  - PLNÁ verze  — návrh na PC, web nomix.cz a deska ESP32-S3 (má dost místa),
 *  - OŘEZANÁ     — desky se 4 MB flash (ESP32, S2, C3): stejné funkce, ale bez obrázků,
 *                  příkladů a dlouhých vysvětlivek (bubliny se zkrátí na jednu větu + odkaz na web).
 *
 * Značky v šabloně (plná verze je bere jako obyčejné komentáře):
 *   / *@rich* / … / *@end* /                 — v ořezané verzi vypadne
 *   / *@rich* / … / *@else  náhrada  @end* /  — v ořezané verzi se nahradí náhradou
 *   <!--@rich--> … <!--@end-->               — totéž pro HTML
 * Bubliny HELP a prohlídka TOUR se v ořezané verzi zkracují samy (první odstavec + odkaz).
 *
 * Použití: node shared/page-build.mjs --mode device --variant lite --out soubor.html */
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

export const WEB_URL = "https://nomix.cz/plugo/";
const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, "..");

const toLF = (s) => s.replace(/\r\n?/g, "\n");

export function stripExports(logic) {
  return logic.split(/\r?\n/).map((l) => (l.startsWith("export ") ? l.slice(7) : l)).join("\n") + "\n";
}

/** Šablona + logika → stránka. mode: device | host | demo. */
export function assemble({ template, logic, mode = "device", demo = null, variant = "full" }) {
  // checkout s core.autocrlf=true (worktree na Windows) má CRLF; ořezání počítá s \n
  template = toLF(template);
  logic = toLF(logic);
  if (!template.includes("/*__LOGIC__*/")) throw new Error("template chybí /*__LOGIC__*/");
  let page = template
    .replace("/*__LOGIC__*/", () => stripExports(logic))
    .replace("__ESP_OS_MODE__", mode)
    .replace("/*__DEMO_DEFAULT__*/null", () => (demo == null ? "null" : JSON.stringify(demo)))
    .replace("__ESP_OS_VARIANT__", variant);
  if (variant === "lite") page = toLite(page);
  return page;
}

export function readSources() {
  return {
    template: fs.readFileSync(path.join(repo, "firmware", "web", "template.html"), "utf8"),
    logic: fs.readFileSync(path.join(repo, "shared", "logic.mjs"), "utf8")
  };
}

/* ---------- ořezání ---------- */
function shortText(jsString) {
  // jsString je obsah JS řetězce v "…" (s \" uvnitř). Vezmi první odstavec, bez značek, první větu.
  const firstP = (jsString.match(/<p[^>]*>([\s\S]*?)<\/p>/) || [null, jsString])[1];
  let text = firstP.replace(/<[^>]+>/g, "").replace(/\s+/g, " ").trim();
  // celý první odstavec; dlouhý se utne na konci věty do 260 znaků
  if (text.length > 260) {
    const cut = text.slice(0, 260);
    const end = Math.max(cut.lastIndexOf(". "), cut.lastIndexOf("! "), cut.lastIndexOf("? "));
    text = end > 60 ? cut.slice(0, end + 1) : cut.replace(/\s+\S*$/, "") + "…";
  }
  return "<p>" + text + "</p><p class='muted'>Podrobně s obrázky: <a href='" + WEB_URL + "' target='_blank' rel='noopener'>nomix.cz/plugo</a></p>";
}
function shortenBodies(block) {
  // řádky typu  "klíč": { t: "…", b: "…" },   nebo  { sel: '…', t: "…", b: "…" },
  return block.replace(/( b: )"((?:[^"\\]|\\.)*)"/g, (all, pre, body) => pre + '"' + shortText(body) + '"');
}
function shortenSection(page, startRe, endMark) {
  let out = "", rest = page, count = 0;
  for (;;) {
    const m = rest.match(startRe);
    if (!m) break;
    const a = m.index + m[0].length;
    const b = rest.indexOf(endMark, a);
    if (b < 0) throw new Error("nenalezen konec sekce " + startRe);
    out += rest.slice(0, a) + shortenBodies(rest.slice(a, b));
    rest = rest.slice(b);
    count++;
  }
  if (!count) throw new Error("nenalezena sekce " + startRe);
  return out + rest;
}

export function toLite(page) {
  let p = toLF(page);
  // 1) označené bloky
  // projdi značky popořadě: /*@rich*/ … /*@end*/ zmizí, /*@rich*/ … /*@else náhrada @end*/ → náhrada
  for (let i = p.indexOf("/*@rich*/"); i >= 0; i = p.indexOf("/*@rich*/", i)) {
    const end = p.indexOf("/*@end*/", i);
    const els = p.indexOf("/*@else", i);
    if (els >= 0 && (end < 0 || els < end)) {
      const close = p.indexOf("@end*/", els);
      if (close < 0) throw new Error("/*@else bez @end*/");
      const alt = p.slice(els + 7, close);
      p = p.slice(0, i) + alt + p.slice(close + 6);
      i += alt.length;
    } else {
      if (end < 0) throw new Error("/*@rich*/ bez /*@end*/");
      p = p.slice(0, i) + p.slice(end + 8);
    }
  }
  p = p.replace(/<!--@rich-->[\s\S]*?<!--@end-->/g, "");
  if (/@rich|@end\*\//.test(p.replace(/\/\*__[A-Z_]+__\*\//g, ""))) throw new Error("neuzavřená značka @rich / @end");
  // 2) bubliny a prohlídka: první věta + odkaz na web
  p = shortenSection(p, /\nconst HELP = \{\n/, "\n};");
  p = shortenSection(p, /\nObject\.assign\(HELP, \{\n/, "\n});");
  p = shortenSection(p, /\nconst TOUR = \[\n/, "\n];");
  return p;
}

/* ---------- příkazová řádka ---------- */
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const arg = (name, def) => {
    const i = process.argv.indexOf("--" + name);
    return i > 0 ? process.argv[i + 1] : def;
  };
  const { template, logic } = readSources();
  const page = assemble({ template, logic, mode: arg("mode", "device"), variant: arg("variant", "full") });
  const out = arg("out", "");
  if (out) fs.writeFileSync(out, page, "utf8");
  else process.stdout.write(page);
}
