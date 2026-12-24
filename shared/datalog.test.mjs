// v3.3: záznamy (logy) čidel — volby, výpočet místa, limit podle desky, shoda s firmwarem.
import assert from "node:assert/strict";
import fs from "node:fs";
import { LOG_EVERY, LOG_KEEP, logRecords, logBytes, logBudgetBytes, logTotalBytes, normalizeLog, validate, fmtBytes, logEveryText, logKeepText, canLog } from "./logic.mjs";

const sensor = (id, every, keep) => ({ id, kind: "sensor", source: "dht22", name: "Čidlo " + id, pin: 4, appearance: "cislo", logEvery: every, logKeep: keep });
const cfg = (board, blocks) => ({ board, wifi: { ssid: "", password: "" }, blocks, rules: [] });

// týden po 10 minutách = 1008 hodnot, 12 kB (3 bloky po 4 kB)
assert.equal(logRecords(sensor("a", 600, 7)), 1008);
assert.equal(logBytes(sensor("a", 600, 7)), 12288);
assert.equal(fmtBytes(12288), "12 kB");
assert.equal(logEveryText(600), "každých 10 min");
assert.equal(logEveryText(3600), "každou hodinu");
assert.equal(logKeepText(7), "1 týden");
assert.equal(logKeepText(3), "3 dny");
assert.equal(logBytes(sensor("a", 0, 7)), 0);
assert.ok(!canLog({ kind: "digital_out" }));

// normalizace: jen nabízené hodnoty, vypnutý záznam pole maže, výstup záznam nemá
const n = sensor("n", 123, 5); normalizeLog(n);
assert.equal(n.logEvery, undefined);
const m = sensor("m", 300, 5); normalizeLog(m);
assert.equal(m.logKeep, 7);
const out = { kind: "digital_out", logEvery: 600 }; normalizeLog(out);
assert.equal(out.logEvery, undefined);

// limit: S3 ~1,1 MB, desky se 4 MB ~132 kB
assert.equal(validate(cfg("esp32s3", [sensor("a", 60, 90)])), "");     // 129600 hodnot ≈ 1 MB
assert.match(validate(cfg("esp32s3", [sensor("a", 60, 365)])), /nevejdou/);
assert.equal(validate(cfg("esp32c3", [sensor("a", 600, 30)])), "");     // 4320 hodnot ≈ 40 kB
assert.match(validate(cfg("esp32c3", [sensor("a", 60, 30)])), /nevejdou/);
assert.ok(logBudgetBytes("esp32") < logBudgetBytes("esp32s3"));
assert.equal(logTotalBytes(cfg("esp32s3", [sensor("a", 600, 7), sensor("b", 600, 7)])), 2 * 12288);

// stejné volby jako firmware (config.cpp) a stejná velikost záznamu (datalog.cpp)
const cpp = fs.readFileSync(new URL("../firmware/src/config.cpp", import.meta.url), "utf8");
const arr = (name) => JSON.parse("[" + cpp.split(name + "[] = {")[1].split("}")[0] + "]");
assert.deepEqual([0, ...arr("kEvery")], LOG_EVERY);
assert.deepEqual(arr("kKeep"), LOG_KEEP);
const dl = fs.readFileSync(new URL("../firmware/src/datalog.cpp", import.meta.url), "utf8");
assert.match(dl, /kHead = 20;/);
assert.match(dl, /kRec = 8;/);
console.log("zaznamy ok");
