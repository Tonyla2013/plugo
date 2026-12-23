import { spawn, execFileSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { BOARDS, DEFAULT_BOARD } from "../shared/logic.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(__dirname, "..");
const firmwareDir = path.join(root, "firmware");
// v3.2: deska se vybírá v návrhu (project.json → board); každá má vlastní prostředí PlatformIO.
function boardId() {
  try {
    const p = readProject();
    return BOARDS[p.board] ? p.board : DEFAULT_BOARD;
  } catch {
    return DEFAULT_BOARD;
  }
}
function boardInfo() { return BOARDS[boardId()]; }
function buildDirFor(id) { return path.join(firmwareDir, ".pio", "build", BOARDS[id].env); }
// zavaděč: ESP32 a S2 od 0x1000, S3 a C3 od 0x0
const BOOTLOADER_AT = { esp32: 0x1000, esp32s2: 0x1000, esp32s3: 0x0, esp32c3: 0x0 };
// ESP_OS_PROJECT: jiný soubor návrhu (např. pro testování bez zásahu do vlastního návrhu).
const projectPath = process.env.ESP_OS_PROJECT ? path.resolve(process.env.ESP_OS_PROJECT) : path.join(__dirname, "project.json");
const defaultPath = path.join(root, "shared", "default.json");
const publicDir = path.join(__dirname, "public");
const port = Number(process.env.PORT || 8787);
const VERSION = "0.1.0";

let building = false;
let buildOk = false;
let buildLog = "";
let pio = null;

function readProject() {
  if (!fs.existsSync(projectPath)) fs.copyFileSync(defaultPath, projectPath);
  return JSON.parse(fs.readFileSync(projectPath, "utf8"));
}

function writeProject(data) {
  fs.writeFileSync(projectPath, JSON.stringify(data, null, 2));
}

function devicePage() {
  const logic = fs.readFileSync(path.join(root, "shared", "logic.mjs"), "utf8")
    .split(/\r?\n/)
    .map((line) => (line.startsWith("export ") ? line.slice(7) : line))
    .join("\n");
  return fs.readFileSync(path.join(firmwareDir, "web", "template.html"), "utf8")
    .replace("/*__LOGIC__*/", logic)
    .replace("__ESP_OS_MODE__", "host")
    .replace("/*__DEMO_DEFAULT__*/null", "null");
}

function canRun(cmd, args) {
  try {
    execFileSync(cmd, args, { stdio: "ignore" });
    return true;
  } catch {
    return false;
  }
}

function detectPio() {
  const candidates = [
    ["py", ["-3", "-m", "platformio"]],
    ["python", ["-m", "platformio"]],
    ["pio", []],
    ["platformio", []]
  ];
  for (const [cmd, prefix] of candidates) {
    if (canRun(cmd, [...prefix, "--version"])) return { cmd, prefix };
  }
  return null;
}

function frameworkBootApp() {
  const home = process.env.USERPROFILE || process.env.HOME || "";
  return path.join(home, ".platformio", "packages", "framework-arduinoespressif32", "tools", "partitions", "boot_app0.bin");
}

function firmwareFile(name) {
  const local = path.join(buildDirFor(boardId()), name);
  if (fs.existsSync(local)) return local;
  if (name === "boot_app0.bin" && fs.existsSync(frameworkBootApp())) return frameworkBootApp();
  return null;
}

function binsReady() {
  return ["bootloader.bin", "partitions.bin", "firmware.bin"].every((name) => firmwareFile(name));
}

function manifest() {
  const parts = [
    ["bootloader.bin", BOOTLOADER_AT[boardId()] ?? 0],
    ["partitions.bin", 0x8000],
    ["boot_app0.bin", 0xe000],
    ["firmware.bin", 0x10000]
  ].filter(([name]) => firmwareFile(name));
  if (!parts.some(([name]) => name === "firmware.bin")) return null;
  if (!parts.some(([name]) => name === "bootloader.bin")) return null;
  return {
    name: "ESP OS",
    version: VERSION,
    new_install_prompt_erase: true,
    builds: [
      {
        chipFamily: boardInfo().chipFamily,
        parts: parts.map(([name, offset]) => ({ path: name, offset }))
      }
    ]
  };
}

function appendLog(chunk) {
  buildLog += chunk.toString();
  if (buildLog.length > 200000) buildLog = buildLog.slice(-200000);
}

function startBuild() {
  if (building) return false;
  if (!pio) throw new Error("PlatformIO není nainstalované. Spusť: py -3 -m pip install -U platformio");
  const project = readProject();
  project.bakeId = "b" + Date.now();
  fs.writeFileSync(path.join(firmwareDir, "baked.json"), JSON.stringify(project, null, 2));
  building = true;
  buildOk = false;
  const id = BOARDS[project.board] ? project.board : DEFAULT_BOARD;
  buildLog = "Sestavuji ESP OS pro " + BOARDS[id].name + "…\n";
  const child = spawn(pio.cmd, [...pio.prefix, "run", "-e", BOARDS[id].env], {
    cwd: firmwareDir,
    env: { ...process.env, PYTHONUTF8: "1", PYTHONIOENCODING: "utf-8" }
  });
  child.stdout.on("data", appendLog);
  child.stderr.on("data", appendLog);
  child.on("close", (code) => {
    building = false;
    buildOk = code === 0 && binsReady();
    appendLog(buildOk ? "\nSestavení hotové.\n" : "\nSestavení selhalo.\n");
  });
  child.on("error", (err) => {
    building = false;
    buildOk = false;
    appendLog("\n" + err.message + "\n");
  });
  return true;
}

function safeHost(value) {
  return /^(\d{1,3}\.){3}\d{1,3}$/.test(value) || value === "esp-os.local";
}

/** Jaký čip má deska na adrese ip (null = nevíme — starší firmware nebo neodpovídá). */
function remoteBoard(ip) {
  return new Promise((resolve) => {
    const req = http.get({ host: ip, port: 80, path: "/api/state", timeout: 4000 }, (res) => {
      const chunks = [];
      res.on("data", (c) => chunks.push(c));
      res.on("end", () => {
        try { resolve(JSON.parse(Buffer.concat(chunks).toString("utf8")).board || null); } catch { resolve(null); }
      });
    });
    req.on("timeout", () => { req.destroy(); resolve(null); });
    req.on("error", () => resolve(null));
  });
}

async function pushOta(ip) {
  const bin = path.join(buildDirFor(boardId()), "firmware.bin");
  if (!fs.existsSync(bin)) throw Object.assign(new Error("Nejdřív firmware sestav."), { plain: true });
  const there = await remoteBoard(ip);
  if (there && BOARDS[there] && there !== boardId()) {
    throw Object.assign(new Error("Deska na " + ip + " je " + BOARDS[there].name + ", ale firmware je sestavené pro " + boardInfo().name + ". Změň desku v návrhu (Systém → Deska) a sestav znovu."), { plain: true });
  }
  const data = fs.readFileSync(bin);
  return new Promise((resolve, reject) => {
    const req = http.request({
      host: ip,
      port: 80,
      path: "/api/ota",
      method: "POST",
      timeout: 120000,
      headers: {
        "Content-Type": "application/octet-stream",
        "Content-Length": data.length
      }
    }, (res) => {
      const chunks = [];
      res.on("data", (c) => chunks.push(c));
      res.on("end", () => resolve({ status: res.statusCode, body: Buffer.concat(chunks).toString("utf8") }));
    });
    req.on("error", reject);
    req.on("timeout", () => req.destroy(new Error("Deska neodpověděla.")));
    req.end(data);
  });
}

function readBody(req, limit = 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let size = 0;
    req.on("data", (c) => {
      size += c.length;
      if (size > limit) {
        reject(new Error("velké"));
        req.destroy();
        return;
      }
      chunks.push(c);
    });
    req.on("end", () => {
      if (!chunks.length) return resolve({});
      try { resolve(JSON.parse(Buffer.concat(chunks).toString("utf8"))); }
      catch (e) { reject(e); }
    });
    req.on("error", reject);
  });
}

function send(res, code, body, type = "application/json; charset=utf-8") {
  const buf = Buffer.isBuffer(body) ? body : Buffer.from(body);
  res.writeHead(code, {
    "Content-Type": type,
    "Content-Length": buf.length,
    "Cache-Control": "no-store"
  });
  res.end(buf);
}

function safeJoin(base, rel) {
  const target = path.resolve(base, rel);
  const home = path.resolve(base);
  if (target !== home && !target.startsWith(home + path.sep)) return null;
  return target;
}

const types = {
  ".html": "text/html; charset=utf-8",
  ".js": "text/javascript; charset=utf-8",
  ".mjs": "text/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".bin": "application/octet-stream",
  ".wasm": "application/wasm",
  ".map": "application/json; charset=utf-8",
  ".svg": "image/svg+xml",
  ".png": "image/png"
};

function vendorDir() {
  return path.join(__dirname, "node_modules", "esp-web-tools", "dist", "web");
}

function sendFile(res, file) {
  if (!file || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
    send(res, 404, "nenalezeno", "text/plain; charset=utf-8");
    return;
  }
  const ext = path.extname(file).toLowerCase();
  send(res, 200, fs.readFileSync(file), types[ext] || "application/octet-stream");
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, "http://localhost");
  try {
    if (req.method === "GET" && (url.pathname === "/" || url.pathname === "/index.html")) {
      sendFile(res, path.join(publicDir, "index.html"));
      return;
    }
    if (req.method === "GET" && url.pathname === "/icon.svg") {
      res.writeHead(200, { "Content-Type": "image/svg+xml" });
      res.end("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 64\"><rect width=\"64\" height=\"64\" rx=\"14\" fill=\"#0e1218\"/><rect x=\"16\" y=\"16\" width=\"32\" height=\"32\" rx=\"5\" fill=\"none\" stroke=\"#e6a23c\" stroke-width=\"4\"/><path d=\"M24 8v8M32 8v8M40 8v8M24 48v8M32 48v8M40 48v8M8 24h8M8 32h8M8 40h8M48 24h8M48 32h8M48 40h8\" stroke=\"#e6a23c\" stroke-width=\"3\" stroke-linecap=\"round\"/><circle cx=\"32\" cy=\"32\" r=\"6\" fill=\"#3e9bff\"/></svg>");
      return;
    }
    if (req.method === "GET" && url.pathname === "/manifest.webmanifest") {
      res.writeHead(200, { "Content-Type": "application/manifest+json" });
      res.end(JSON.stringify({ name: "ESP OS", short_name: "ESP OS", start_url: "/ui/", display: "standalone", background_color: "#0e1218", theme_color: "#0e1218", icons: [{ src: "/icon.svg", sizes: "any", type: "image/svg+xml" }] }));
      return;
    }
    if (req.method === "GET" && (url.pathname === "/ui" || url.pathname === "/ui/")) {
      send(res, 200, devicePage(), "text/html; charset=utf-8");
      return;
    }
    if (req.method === "GET" && url.pathname === "/api/config") {
      send(res, 200, JSON.stringify(readProject()));
      return;
    }
    if (req.method === "POST" && url.pathname === "/api/config") {
      const data = await readBody(req);
      if (!data || !Array.isArray(data.blocks)) {
        send(res, 400, JSON.stringify({ ok: false, error: "Chybí seznam prvků." }));
        return;
      }
      writeProject(data);
      send(res, 200, JSON.stringify({ ok: true }));
      return;
    }
    if (req.method === "POST" && url.pathname === "/api/reset") {
      fs.copyFileSync(defaultPath, projectPath);
      send(res, 200, JSON.stringify({ ok: true }));
      return;
    }
    if (req.method === "POST" && url.pathname === "/api/build") {
      if (!pio) {
        send(res, 500, JSON.stringify({ ok: false, error: "PlatformIO není dostupné." }));
        return;
      }
      if (!startBuild()) {
        send(res, 409, JSON.stringify({ ok: false, error: "Sestavení už běží." }));
        return;
      }
      send(res, 200, JSON.stringify({ ok: true }));
      return;
    }
    if (req.method === "GET" && url.pathname === "/api/status") {
      send(res, 200, JSON.stringify({
        version: VERSION,
        building,
        ok: buildOk,
        ready: !!manifest(),
        board: boardId(),
        boardName: boardInfo().name,
        pio: !!pio,
        log: buildLog
      }));
      return;
    }
    if (req.method === "POST" && url.pathname === "/api/ota-push") {
      const data = await readBody(req);
      const ip = String(data.ip || "").trim();
      if (!safeHost(ip)) {
        send(res, 400, JSON.stringify({ ok: false, error: "Zadej IPv4 adresu desky, třeba 192.168.4.1." }));
        return;
      }
      try {
        const result = await pushOta(ip);
        const ok = result.status >= 200 && result.status < 300;
        send(res, ok ? 200 : 502, JSON.stringify({ ok, status: result.status, body: result.body }));
      } catch (err) {
        send(res, 502, JSON.stringify({ ok: false, error: err.plain ? err.message : "Deska neodpověděla. Je na stejné síti? " + err.message }));
      }
      return;
    }
    if (url.pathname === "/firmware/manifest.json") {
      const body = manifest();
      if (!body) {
        send(res, 404, JSON.stringify({ error: "Firmware ještě není sestavené." }));
        return;
      }
      send(res, 200, JSON.stringify(body));
      return;
    }
    if (url.pathname.startsWith("/firmware/")) {
      const name = path.basename(url.pathname);
      const allowed = new Set(["bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin"]);
      if (!allowed.has(name)) {
        send(res, 404, "nenalezeno", "text/plain; charset=utf-8");
        return;
      }
      sendFile(res, firmwareFile(name));
      return;
    }
    if (url.pathname.startsWith("/vendor/")) {
      const rel = decodeURIComponent(url.pathname.slice("/vendor/".length));
      sendFile(res, safeJoin(vendorDir(), rel));
      return;
    }
    send(res, 404, "nenalezeno", "text/plain; charset=utf-8");
  } catch (err) {
    send(res, 500, JSON.stringify({ ok: false, error: err.message || "Chyba serveru." }));
  }
});

readProject();
pio = detectPio();
if (binsReady()) {
  buildOk = true;
  buildLog = "Na disku je sestavené firmware pro " + boardInfo().name + ".\n";
}
server.listen(port, "0.0.0.0", () => {
  console.log("ESP OS host: http://localhost:" + port);
  console.log(pio ? "PlatformIO: " + pio.cmd + " " + pio.prefix.join(" ") : "PlatformIO nenalezeno");
});
