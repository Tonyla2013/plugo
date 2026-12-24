import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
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
const html = assemble({ template: fs.readFileSync(path.join(root, "firmware", "web", "template.html"), "utf8"), logic: fs.readFileSync(path.join(root, "shared", "logic.mjs"), "utf8"), mode: "demo", demo, variant: "full" });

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
