Import("env")
from pathlib import Path

root = Path(env["PROJECT_DIR"])
repo = root.parent

import os
# Jazyk firmwaru: PLUGO_LANG=en → anglická stránka, portál i hlášky (lang.h). Výchozí čeština.
LANG = os.environ.get("PLUGO_LANG", "cs").strip().lower() or "cs"
if LANG not in ("cs", "en"):
    raise SystemExit("PLUGO_LANG musi byt cs nebo en")
if LANG == "en":
    env.Append(CPPDEFINES=["PLUGO_LANG_EN"])


def strip_export(text):
    lines = []
    for line in text.splitlines():
        if line.startswith("export "):
            lines.append(line[len("export "):])
        else:
            lines.append(line)
    return "\n".join(lines) + "\n"


def write_page():
    logic = (repo / "shared" / "logic.mjs").read_text(encoding="utf-8")
    html = (root / "web" / "template.html").read_text(encoding="utf-8")
    if "/*__LOGIC__*/" not in html:
        raise SystemExit("template chybi /*__LOGIC__*/")
    # v3.4: ESP32-S3 dostane plnou stránku, desky se 4 MB flash ořezanou (bez obrázků,
    # příkladů a dlouhých vysvětlivek). Ořezání dělá shared/page-build.mjs (Node.js);
    # bez Node se použije plná verze (vejde se taky, jen zabere víc místa).
    variant = "full" if env["PIOENV"] == "esp32s3" else "lite"
    page = None
    import subprocess, shutil
    node = shutil.which("node")
    if node:
        try:
            page = subprocess.run(
                [node, str(repo / "shared" / "page-build.mjs"), "--mode", "device", "--variant", variant, "--lang", LANG],
                check=True, capture_output=True, cwd=str(repo),
            ).stdout.decode("utf-8")
        except Exception as e:
            print("ESP OS page: page-build.mjs selhal (" + str(e) + "), pouziji plnou verzi")
            page = None
    else:
        print("ESP OS page: Node.js nenalezen, pouziji plnou verzi")
    if page is None:
        if LANG != "cs":
            raise SystemExit("Anglicky firmware potrebuje Node.js (preklad stranky)")
        variant = "full"
        page = html.replace("/*__LOGIC__*/", strip_export(logic), 1).replace("__ESP_OS_MODE__", "device", 1).replace("__PLUGO_LANG__", "cs", 1).replace("__ESP_OS_VARIANT__", "full", 1)
    if ")HTML" in page:
        raise SystemExit("HTML obsahuje oddelovac )HTML")
    # v3.2: stránka jde do desky zkomprimovaná (gzip, ~160 kB místo ~600 kB),
    # ať se firmware vejde i na desky se 4 MB flash.
    import gzip
    raw = page.encode("utf-8")
    gz = gzip.compress(raw, compresslevel=9, mtime=0)
    rows = []
    for i in range(0, len(gz), 32):
        rows.append(",".join(str(b) for b in gz[i:i + 32]))
    (root / "src" / "web_page.h").write_text(
        "#pragma once\n#include <stdint.h>\n#include <stddef.h>\n"
        "static const uint8_t INDEX_HTML_GZ[] = {\n" + ",\n".join(rows) + "\n};\n"
        "static const size_t INDEX_HTML_GZ_LEN = " + str(len(gz)) + ";\n",
        encoding="utf-8",
    )
    print("ESP OS page (" + variant + ", " + LANG + ")", len(raw), "B, gzip", len(gz), "B")


def write_portal():
    import subprocess, shutil
    html = None
    node = shutil.which("node")
    if node:
        try:
            html = subprocess.run(
                [node, str(repo / "shared" / "page-build.mjs"), "--portal", "--lang", LANG],
                check=True, capture_output=True, cwd=str(repo),
            ).stdout.decode("utf-8")
        except Exception as e:
            print("ESP OS portal: page-build.mjs selhal (" + str(e) + ")")
    if html is None:
        if LANG != "cs":
            raise SystemExit("Anglicky firmware potrebuje Node.js (preklad portalu)")
        html = (root / "web" / "portal.html").read_text(encoding="utf-8")
    if ")PORTAL" in html:
        raise SystemExit("portal.html obsahuje oddelovac )PORTAL")
    (root / "src" / "portal_page.h").write_text(
        "#pragma once\n#include <pgmspace.h>\nstatic const char PORTAL_HTML[] PROGMEM = R\"PORTAL(" + html + ")PORTAL\";\n",
        encoding="utf-8",
    )


def write_bake():
    baked = root / "baked.json"
    project = repo / "host" / "project.json"
    default = repo / "shared" / "default.json"
    # ESP_OS_BAKE=default: veřejné sestavení (make-release, instalace z webu) — jen výchozí
    # návrh, nikdy vlastní Wi‑Fi heslo z baked.json / project.json.
    if os.environ.get("ESP_OS_BAKE") == "default":
        src = default
    else:
        src = baked if baked.exists() else project if project.exists() else default
    js = src.read_text(encoding="utf-8").strip()
    if ")BAKED" in js:
        raise SystemExit("JSON obsahuje oddelovac )BAKED")
    (root / "src" / "baked_config.h").write_text(
        "#pragma once\nstatic const char BAKED_CONFIG[] = R\"BAKED(\n" + js + "\n)BAKED\";\n",
        encoding="utf-8",
    )
    print("ESP OS bake", src.name, len(js), "B")


write_page()
write_portal()
write_bake()
