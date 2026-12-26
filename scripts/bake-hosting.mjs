import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { createRequire } from "node:module";
import { assemble } from "../shared/page-build.mjs";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const outDir = path.join(root, "Hosting", "espos");

function stripExports(logic) {
  return logic
    .split(/\r?\n/)
    .map((line) => (line.startsWith("export ") ? line.slice(7) : line))
    .join("\n");
}

function sanitizeDemoConfig(raw) {
  const cfg = JSON.parse(JSON.stringify(raw));
  cfg.bakeId = "demo-hosting";
  cfg.wifi = {
    ssid: "",
    password: "",
    static: false,
    ip: "",
    gateway: "",
    mask: "255.255.255.0",
    dns: ""
  };
  if (!cfg.mqtt || typeof cfg.mqtt !== "object") {
    cfg.mqtt = { enabled: false, host: "", port: 1883, user: "", password: "", prefix: "esp_os" };
  } else {
    cfg.mqtt = {
      ...cfg.mqtt,
      enabled: false,
      host: "",
      user: "",
      password: ""
    };
  }
  for (const b of cfg.blocks || []) {
    // jen teploměr umí zdroj „sim“; u ostatních čidel by „sim“ neprošel kontrolou návrhu
    // a ukázka by nešla uložit (ani nahrát do desky)
    if (b && b.kind === "temperature" && b.source !== "sim") b.source = "sim";
  }
  return cfg;
}

function pickDemoSource() {
  const projectPath = path.join(root, "host", "project.json");
  const defaultPath = path.join(root, "shared", "default.json");
  if (fs.existsSync(projectPath)) {
    try {
      const project = JSON.parse(fs.readFileSync(projectPath, "utf8"));
      if (Array.isArray(project.blocks) && project.blocks.length) return project;
    } catch (e) {}
  }
  return JSON.parse(fs.readFileSync(defaultPath, "utf8"));
}

const logic = stripExports(fs.readFileSync(path.join(root, "shared", "logic.mjs"), "utf8"));
const demo = sanitizeDemoConfig(pickDemoSource());
// web je vždy plná verze — co nejvíc obrázků a vysvětlivek
let html = assemble({ template: fs.readFileSync(path.join(root, "firmware", "web", "template.html"), "utf8"), logic: fs.readFileSync(path.join(root, "shared", "logic.mjs"), "utf8"), mode: "demo", demo, variant: "full" });

// Ochrana autorství: skript stránky na webu zhustit a zamaskovat (terser). Terser není součást
// projektu — cestu k jeho node_modules dá proměnná ESPOS_TERSER (bez ní se stránka nezamaskuje).
const NOTICE = "/*! ESP OS © 2026 Tonda Školas. Všechna práva vyhrazena. Šíření, úpravy, prodej a vydávání za vlastní bez písemného svolení autora zakázáno. */";
async function protect(page) {
  const dir = process.env.ESPOS_TERSER;
  if (!dir) { console.warn("POZOR: ESPOS_TERSER nenastaveno — stránka NENÍ zamaskovaná"); return page; }
  const { minify } = createRequire(path.join(dir, "x.js"))("terser");
  const open = page.indexOf("<script>");
  const close = page.lastIndexOf("</script>");
  if (open < 0 || close < open) throw new Error("skript ve stránce nenalezen");
  const src = page.slice(open + 8, close);
  const out = await minify(src, {
    compress: { passes: 2 },
    mangle: { toplevel: true },
    format: { comments: false, preamble: NOTICE, ascii_only: false }
  });
  if (!out.code) throw new Error("zamaskování selhalo");
  // „</script>“ uvnitř řetězců by HTML ukončilo skript předčasně
  const code = out.code.replace(/<\/script/gi, "<\\/script");
  return page.slice(0, open + 8) + code + page.slice(close);
}
html = await protect(html);

fs.mkdirSync(outDir, { recursive: true });
fs.writeFileSync(path.join(outDir, "index.html"), html, "utf8");
fs.writeFileSync(
  path.join(root, "Hosting", "README.txt"),
  [
    "ESP OS — statická ukázka pro hosting",
    "",
    "1) Celý obsah složky Hosting/espos nahraj na web (FTP / FileZilla) do složky espos.",
    "2) Otevři https://TVUJ-WEB/espos/ (nebo /espos/index.html).",
    "3) Funguje bez serveru: karty, křivky, automatizace, uložení v localStorage prohlížeče.",
    "4) Obnovení ukázky: Systém → Obnovit ukázkový návrh.",
    "",
    "Přegenerování: node scripts/bake-hosting.mjs",
    ""
  ].join("\n"),
  "utf8"
);

console.log("Hosting/espos/index.html", html.length, "bytes,", (demo.blocks || []).length, "blocks");
