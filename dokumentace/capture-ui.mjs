import fs from "fs";
import path from "path";
import { createRequire } from "module";
import { fileURLToPath } from "url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const require = createRequire(path.join(__dirname, "../host/package.json"));
const puppeteer = require("puppeteer-core");

const out = path.join(__dirname, "obrazky");
fs.mkdirSync(out, { recursive: true });

const edge =
  process.env.EDGE_PATH ||
  "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe";

const browser = await puppeteer.launch({
  executablePath: edge,
  headless: "new",
  defaultViewport: { width: 1440, height: 920 },
  args: ["--disable-gpu", "--no-sandbox"]
});

const page = await browser.newPage();
await page.setViewport({ width: 1440, height: 920 });

async function shot(name) {
  const file = path.join(out, name);
  await page.screenshot({ path: file, fullPage: true });
  console.log("ok", name, fs.statSync(file).size);
}

await page.goto("http://localhost:8787/ui/", { waitUntil: "networkidle0", timeout: 60000 });
await page.waitForSelector("header", { timeout: 20000 });
await new Promise((r) => setTimeout(r, 900));
await shot("01-plocha.png");

await page.click('[data-act="add"]');
await new Promise((r) => setTimeout(r, 600));
await shot("02-pridat.png");

await page.click('[data-act="dash"]');
await new Promise((r) => setTimeout(r, 400));
await page.click('[data-act="guide"]');
await new Promise((r) => setTimeout(r, 600));
await shot("03-navod.png");

await page.click('[data-act="system"]');
await new Promise((r) => setTimeout(r, 600));
await shot("04-system.png");

await page.click('[data-act="kdyz"]');
await new Promise((r) => setTimeout(r, 700));
await shot("05-automatizace-seznam.png");

for (const [id, file] of [
  ["raut1", "06-auto-jednoducha.png"],
  ["raut2", "07-auto-stredni.png"],
  ["raut3", "08-auto-slozita.png"]
]) {
  await page.click('[data-act="kdyz"]');
  await new Promise((r) => setTimeout(r, 500));
  const opened = await page.evaluate((rid) => {
    const btn =
      document.querySelector(`button[data-act="open"][data-id="${rid}"]`) ||
      document.querySelector(`[data-id="${rid}"] button[data-act="open"]`);
    if (btn) {
      btn.click();
      return true;
    }
    return false;
  }, id);
  console.log("open", id, opened);
  await new Promise((r) => setTimeout(r, 800));
  await shot(file);
}

await page.goto("http://localhost:8787/", { waitUntil: "networkidle0", timeout: 30000 });
await new Promise((r) => setTimeout(r, 600));
await shot("09-sestaveni.png");

await page.goto("http://localhost:8787/ui/", { waitUntil: "networkidle0", timeout: 60000 });
await new Promise((r) => setTimeout(r, 700));
await page.evaluate(() => {
  const btn =
    document.querySelector('button[data-act="open"][data-id="boled1"]') ||
    document.querySelector('[data-id="boled1"] button[data-act="open"]');
  if (btn) btn.click();
});
await new Promise((r) => setTimeout(r, 700));
await shot("10-oled-nastaveni.png");

await page.click('[data-act="dash"]');
await new Promise((r) => setTimeout(r, 400));
await page.evaluate(() => {
  const btn =
    document.querySelector('button[data-act="open"][data-id="b80leof"]') ||
    document.querySelector('[data-id="b80leof"] button[data-act="open"]');
  if (btn) btn.click();
});
await new Promise((r) => setTimeout(r, 700));
await shot("11-skupina-pwm.png");

await browser.close();
console.log("done");
