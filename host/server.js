import { spawn, execFileSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { BOARDS, DEFAULT_BOARD } from "../shared/logic.mjs";
import { assemble, readSources } from "../shared/page-build.mjs";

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

// Návrh na PC je vždy plná verze; /ui?lite=1 ukáže, jak bude vypadat ořezaná verze pro 4MB desky.
function devicePage(lite) {
  return assemble({ ...readSources(), mode: "host", variant: lite ? "lite" : "full" });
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
    name: "Plugo",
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
  buildLog = "Sestavuji Plugo pro " + BOARDS[id].name + "…\n";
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

/** Jen deska v domácí síti: soukromá IPv4 (10.x, 172.16–31.x, 192.168.x) nebo plugo.local.
 *  Dřív stačily „4 čísla s tečkami“ — šlo poslat data kamkoli (127.0.0.1, veřejné adresy…). */
const LAN = process.env.PLUGO_HOST_LAN === "1";

function safeHost(value) {
  if (value === "plugo.local") return true;
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(value);
  if (!m) return false;
  const [a, b, c, d] = m.slice(1).map(Number);
  if ([a, b, c, d].some((x) => x > 255) || d === 0 || d === 255) return false;
  return a === 10 || (a === 172 && b >= 16 && b <= 31) || (a === 192 && b === 168);
}

/** Požadavek jen z tohoto počítače a z vlastní stránky — cizí web (CSRF) ani přesměrovaná doména (DNS rebinding) nesmí. */
function requestOk(req) {
  const host = String(req.headers.host || "").replace(/:\d+$/, "").toLowerCase();
  if (!["localhost", "127.0.0.1", "[::1]"].includes(host) && !(LAN && host)) return false;
  if (req.method === "GET" || req.method === "HEAD") return true;
  const origin = req.headers.origin;
  if (!origin) return true;  // nástroje bez prohlížeče
  try { return new URL(origin).host.toLowerCase() === String(req.headers.host || "").toLowerCase(); } catch { return false; }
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

async function pushOta(ip, pin) {
  const bin = path.join(buildDirFor(boardId()), "firmware.bin");
  if (!fs.existsSync(bin)) throw Object.assign(new Error("Nejdřív firmware sestav."), { plain: true });
  const there = await remoteBoard(ip);
  if (there && BOARDS[there] && there !== boardId()) {
    throw Object.assign(new Error("Deska na " + ip + " je " + BOARDS[there].name + ", ale firmware je sestavené pro " + boardInfo().name + ". Změň desku v návrhu (Systém → Deska) a sestav znovu."), { plain: true });
  }
  // deska přijímá firmware jako formulář (multipart) — surová data dřív končila nedostatkem paměti
  const file = fs.readFileSync(bin);
  const boundary = "----plugo" + Date.now().toString(16);
  const data = Buffer.concat([
    Buffer.from("--" + boundary + "\r\nContent-Disposition: form-data; name=\"firmware\"; filename=\"firmware.bin\"\r\nContent-Type: application/octet-stream\r\n\r\n"),
    file,
    Buffer.from("\r\n--" + boundary + "--\r\n")
  ]);
  return new Promise((resolve, reject) => {
    const req = http.request({
      host: ip,
      port: 80,
      path: "/api/ota",
      method: "POST",
      timeout: 120000,
      headers: {
        "Content-Type": "multipart/form-data; boundary=" + boundary,
        "Content-Length": data.length,
        ...(pin ? { "X-Plugo-Pin": String(pin).replace(/\D/g, "").slice(0, 8) } : {})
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
  let url;
  try { url = new URL(req.url, "http://localhost"); } catch { send(res, 400, "špatná adresa", "text/plain; charset=utf-8"); return; }
  if (!requestOk(req)) { send(res, 403, JSON.stringify({ ok: false, error: "Jen z tohoto počítače." })); return; }
  try {
    if (req.method === "GET" && url.pathname === "/install.html") {
      sendFile(res, path.join(publicDir, "install.html"));
      return;
    }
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
      res.end(JSON.stringify({ name: "Plugo", short_name: "Plugo", start_url: "/ui/", display: "standalone", background_color: "#0e1218", theme_color: "#0e1218", icons: [{ src: "/icon.svg", sizes: "any", type: "image/svg+xml" }] }));
      return;
    }
    if (req.method === "GET" && (url.pathname === "/ui" || url.pathname === "/ui/")) {
      send(res, 200, devicePage(url.searchParams.get("lite") === "1"), "text/html; charset=utf-8");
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
        const result = await pushOta(ip, data.pin);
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
// Jen tento počítač. Kdo chce náhled i z telefonu v síti: PLUGO_HOST_LAN=1 (pak ale může každý v síti).
server.listen(port, LAN ? "0.0.0.0" : "127.0.0.1", () => {
  console.log("Plugo host: http://localhost:" + port + (LAN ? " (i z místní sítě)" : ""));
  console.log(pio ? "PlatformIO: " + pio.cmd + " " + pio.prefix.join(" ") : "PlatformIO nenalezeno");
});
