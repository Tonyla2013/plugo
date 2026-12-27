/* PŘEKLAD STRÁNKY — slovník čeština → angličtina (shared/i18n/en.json)
 * Česká stránka se nemění. Anglická vznikne při sestavení: každý textový řetězec
 * v JS (i části `šablon`) a české texty v HTML hlavičce se vymění podle slovníku.
 * Klíč = text řetězce tak, jak ho vidí program (po rozbalení \n, \" …).
 * Hodnota "" = zatím nepřeloženo (zůstane česky), null = NEPŘEKLÁDAT (text se
 * porovnává v programu nebo je to název, který musí zůstat stejný).
 * Bez závislostí — stačí holý Node. */

export const CZ = /[áčďéěíňóřšťúůýžÁČĎÉĚÍŇÓŘŠŤÚŮÝŽ]/;

const KEYWORDS_BEFORE_REGEX = new Set(["return", "typeof", "instanceof", "in", "of", "new", "delete", "void", "throw", "case", "do", "else", "yield", "await"]);

/** Najde v JS všechny řetězce a části šablon. Vrací {kind, start, end, quote, value}. */
export function scanJs(src) {
  const out = [];
  let i = 0;
  let prev = ""; // poslední významný token: "id:xxx", "num", "str", nebo interpunkce
  const braceStack = []; // pro ${ … } uvnitř šablon: true = šablona, false = obyčejná {
  const n = src.length;
  const isIdStart = (c) => /[A-Za-z_$\u00c0-\uffff]/.test(c);
  const isId = (c) => /[A-Za-z0-9_$\u00c0-\uffff]/.test(c);
  function regexAllowed() {
    if (!prev) return true;
    if (prev === "num" || prev === "str" || prev === "tpl") return false;
    if (prev.startsWith("id:")) return KEYWORDS_BEFORE_REGEX.has(prev.slice(3));
    return !(prev === ")" || prev === "]" || prev === "}");
  }
  function readTemplatePart(startQuote) {
    // i ukazuje za ` nebo za } ; čte do ` nebo ${
    const s = i;
    while (i < n) {
      const c = src[i];
      if (c === "\\") { i += 2; continue; }
      if (c === "`") {
        out.push({ kind: "tpl", start: s, end: i, quote: "`", raw: src.slice(s, i) });
        i++;
        prev = "tpl";
        return;
      }
      if (c === "$" && src[i + 1] === "{") {
        out.push({ kind: "tpl", start: s, end: i, quote: "`", raw: src.slice(s, i) });
        i += 2;
        braceStack.push(true);
        prev = "{";
        return;
      }
      i++;
    }
    throw new Error("neukončená šablona od " + startQuote);
  }
  while (i < n) {
    const c = src[i];
    if (c === " " || c === "\t" || c === "\n" || c === "\r" || c === "\u00a0" || c === "\ufeff") { i++; continue; }
    if (c === "/" && src[i + 1] === "/") { while (i < n && src[i] !== "\n") i++; continue; }
    if (c === "/" && src[i + 1] === "*") { const e = src.indexOf("*/", i + 2); i = e < 0 ? n : e + 2; continue; }
    if (c === '"' || c === "'") {
      const s = ++i;
      while (i < n && src[i] !== c) { if (src[i] === "\\") i++; i++; }
      out.push({ kind: "str", start: s, end: i, quote: c, raw: src.slice(s, i) });
      i++;
      prev = "str";
      continue;
    }
    if (c === "`") { i++; readTemplatePart(i); continue; }
    if (c === "{") { braceStack.push(false); prev = "{"; i++; continue; }
    if (c === "}") {
      const tpl = braceStack.pop();
      i++;
      if (tpl) readTemplatePart(i);
      else prev = "}";
      continue;
    }
    if (c === "/" && regexAllowed()) {
      i++;
      let cls = false;
      while (i < n) {
        const d = src[i];
        if (d === "\\") { i += 2; continue; }
        if (d === "[") cls = true;
        else if (d === "]") cls = false;
        else if (d === "/" && !cls) break;
        else if (d === "\n") throw new Error("regulární výraz přes řádek na " + i);
        i++;
      }
      i++;
      while (i < n && /[a-z]/.test(src[i])) i++;
      prev = "num";
      continue;
    }
    if (/[0-9]/.test(c) || (c === "." && /[0-9]/.test(src[i + 1]))) {
      while (i < n && /[0-9A-Za-z_.]/.test(src[i])) i++;
      prev = "num";
      continue;
    }
    if (isIdStart(c)) {
      const s = i;
      while (i < n && isId(src[i])) i++;
      prev = "id:" + src.slice(s, i);
      continue;
    }
    prev = c;
    i++;
  }
  for (const t of out) t.value = decode(t.raw);
  return out;
}

export function decode(raw) {
  return raw.replace(/\\(u\{[0-9a-fA-F]+\}|u[0-9a-fA-F]{4}|x[0-9a-fA-F]{2}|\r\n|[\s\S])/g, (m, e) => {
    if (e[0] === "u" && e[1] === "{") return String.fromCodePoint(parseInt(e.slice(2, -1), 16));
    if (e[0] === "u" && e.length === 5) return String.fromCharCode(parseInt(e.slice(1), 16));
    if (e[0] === "x" && e.length === 3) return String.fromCharCode(parseInt(e.slice(1), 16));
    if (e === "\n" || e === "\r\n") return "";
    return { n: "\n", t: "\t", r: "\r", b: "\b", f: "\f", v: "\v", 0: "\0" }[e] ?? e;
  });
}

export function encode(value, quote) {
  let s = value.replace(/\\/g, "\\\\").replace(/\n/g, "\\n").replace(/\r/g, "\\r").replace(/\t/g, "\\t");
  if (quote === "`") s = s.replace(/`/g, "\\`").replace(/\$\{/g, "\\${");
  else s = s.split(quote).join("\\" + quote);
  // </script uvnitř stránky by ukončil skript
  return s.replace(/<\/script/gi, "<\\/script");
}

/** Texty v HTML mimo skript: obsah značek a atributy title/content/placeholder/aria-label/alt. */
function scanHtml(html) {
  const out = [];
  const re = />([^<>]+)<|\b(title|content|placeholder|aria-label|alt)="([^"]*)"/g;
  let m;
  while ((m = re.exec(html))) {
    if (m[1] != null) {
      const s = m.index + 1;
      out.push({ kind: "html", start: s, end: s + m[1].length, raw: m[1], value: m[1].trim(), pad: m[1].match(/^\s*/)[0], padEnd: m[1].match(/\s*$/)[0] });
    } else {
      const s = m.index + m[0].indexOf('"') + 1;
      out.push({ kind: "attr", start: s, end: s + m[3].length, raw: m[3], value: m[3] });
    }
  }
  return out;
}

/** Rozdělí sestavenou stránku na HTML (před a za skriptem) a JS. */
function splitPage(page) {
  const m = /<script(?:\s[^>]*)?>/.exec(page);
  const b = page.lastIndexOf("</script>");
  if (!m || b < m.index) throw new Error("stránka bez <script>");
  return { a: m.index + m[0].length, b };
}

/** Všechny řetězce stránky s polohou (HTML hlavička, JS, HTML za skriptem). */
export function pageTokens(page) {
  const { a, b } = splitPage(page);
  const items = [];
  for (const t of scanHtml(page.slice(0, a))) items.push(t);
  for (const t of scanJs(page.slice(a, b))) items.push({ ...t, start: t.start + a, end: t.end + a });
  for (const t of scanHtml(page.slice(b))) items.push({ ...t, start: t.start + b, end: t.end + b });
  return items.filter((t) => t.value);
}

/** Slova, která jsou kód (proměnné, třídy, atributy, hodnoty jako "pwm_curve") — ne čeština. */
function codeWords(page) {
  const { a, b } = splitPage(page);
  const js = page.slice(a, b);
  const code = new Set();
  const toks = scanJs(js);
  const parts = [];
  let at = 0;
  for (const t of toks) { parts.push(js.slice(at, t.start)); at = t.end; }
  parts.push(js.slice(at));
  const rest = parts.join(" ");
  for (const m of rest.matchAll(/[A-Za-z_$][\w$]*/g)) code.add(m[0].toLowerCase());
  for (const t of toks) if (/^[a-z_][\w-]*$/.test(t.value)) for (const w of t.value.split(/[-_]/)) code.add(w.toLowerCase());
  for (const m of page.slice(0, a).matchAll(/[a-z][a-z-]+/g)) for (const w of m[0].split("-")) code.add(w);
  for (const m of page.matchAll(/\s([a-z-]+)="/g)) code.add(m[1]);
  return code;
}

/** Text bez značek, ale s texty z atributů title/placeholder/aria-label/alt. */
const ATTR_TEXT = /\b(?:title|placeholder|aria-label|alt)="([^"]*)"/g;
const stripTags = (v) => (v || "").replace(/<[^>]*>/g, (m) => " " + [...m.matchAll(ATTR_TEXT)].map((a) => a[1]).join(" ") + " ").replace(/&[a-z]+;/g, " ");

/** Česká slova bez diakritiky, která slovník zná (jsou v českých klíčích, ale v žádném překladu). */
function dictWords(dict) {
  const words = (s) => stripTags(s).toLowerCase().match(/[a-záčďéěíňóřšťúůýž]{2,}/g) || [];
  const cz = new Set();
  const en = new Set();
  for (const [k, v] of Object.entries(dict || {})) {
    if (typeof v !== "string" || !v) continue;
    for (const w of words(k)) cz.add(w);
    for (const w of words(v)) en.add(w);
  }
  for (const w of en) cz.delete(w);
  return { cz, words };
}

/** Texty, které vypadají jako čeština: diakritika, slovo, které není kód,
 *  nebo české slovo známé ze slovníku (zachytí i „vypnuto“, „na desce“…). */
export function czechTexts(page, dict = null) {
  const code = codeWords(page);
  const known = dictWords(dict);
  const plain = stripTags;
  const out = [];
  const seen = new Set();
  for (const t of pageTokens(page)) {
    const v = t.value;
    if (seen.has(v)) continue;
    const ws = plain(v).match(/[A-Za-z]{2,}/g) || [];
    if (CZ.test(v) || ws.some((w) => /[a-z]/.test(w) && !code.has(w.toLowerCase())) || known.words(v).some((w) => known.cz.has(w))) {
      seen.add(v);
      out.push(v);
    }
  }
  return out;
}

/** Přeloží stránku podle slovníku. Nepřeložené texty zůstanou česky. */
export function translatePage(page, dict) {
  const items = pageTokens(page);
  const parts = [];
  let at = 0;
  for (const t of items) {
    const en = dict[t.value];
    if (typeof en !== "string" || !en) continue;
    let rep;
    if (t.kind === "html") rep = t.pad + en + t.padEnd;
    else if (t.kind === "attr") rep = en.replace(/"/g, "&quot;");
    else rep = encode(en, t.quote);
    parts.push(page.slice(at, t.start), rep);
    at = t.end;
  }
  parts.push(page.slice(at));
  return parts.join("").replace('<html lang="cs">', '<html lang="en">');
}

/** Texty, které ve slovníku chybí nebo jsou prázdné (null = záměrně nepřekládat). */
export function missing(page, dict) {
  return czechTexts(page, dict).filter((v) => dict[v] !== null && !(typeof dict[v] === "string" && dict[v]));
}
