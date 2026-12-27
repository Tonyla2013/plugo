/* Slovník překladu: najde všechny české texty stránky a doplní je do shared/i18n/en.json.
 *   node scripts/i18n-extract.mjs          — doplní chybějící klíče (hodnota "") a vypíše stav
 *   node scripts/i18n-extract.mjs --check  — jen kontrola: skončí chybou, když něco chybí
 * Hodnota "" = ještě nepřeloženo, null = záměrně nepřekládat (např. text, který posílá deska). */
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { assemble, installPage, portalPage, readSources, toLite } from "../shared/page-build.mjs";
import { czechTexts } from "../shared/i18n.mjs";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const file = path.join(root, "shared", "i18n", "en.json");
const check = process.argv.includes("--check");

const dict = fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, "utf8")) : {};
const src = readSources();
const full = assemble({ ...src, mode: "demo", variant: "full" });
const lite = toLite(full, "cs", { shorten: false });
const demo = JSON.parse(fs.readFileSync(path.join(root, "shared", "default.json"), "utf8"));
const sample = assemble({ ...src, mode: "demo", demo, variant: "full" });
const texts = [...new Set([...czechTexts(full, dict), ...czechTexts(lite, dict), ...czechTexts(sample, dict), ...czechTexts(portalPage(), dict), ...czechTexts(installPage(), dict)])];
const todo = texts.filter((t) => dict[t] !== null && !(typeof dict[t] === "string" && dict[t]));
const unused = Object.keys(dict).filter((k) => !texts.includes(k));
console.log("textů:", texts.length, "přeloženo:", texts.length - todo.length, "chybí:", todo.length, "nepoužité klíče:", unused.length);
if (check) {
  for (const t of todo.slice(0, 20)) console.log("  chybí:", JSON.stringify(t).slice(0, 100));
  process.exit(todo.length ? 1 : 0);
}
let added = 0;
for (const t of texts) if (!(t in dict)) { dict[t] = ""; added++; }
fs.mkdirSync(path.dirname(file), { recursive: true });
fs.writeFileSync(file, JSON.stringify(dict, null, 1) + "\n", "utf8");
console.log("doplněno klíčů:", added, "→", path.relative(root, file));
