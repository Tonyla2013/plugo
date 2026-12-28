from pathlib import Path

root = Path(__file__).resolve().parent.parent / "firmware"
repo = root.parent
logic = (repo / "shared" / "logic.mjs").read_text(encoding="utf-8")
lines = []
for line in logic.splitlines():
    lines.append(line[7:] if line.startswith("export ") else line)
logic_js = "\n".join(lines) + "\n"
html = (root / "web" / "template.html").read_text(encoding="utf-8")
page = (
    html.replace("/*__LOGIC__*/", logic_js, 1)
    .replace("__ESP_OS_MODE__", "device", 1)
    .replace("__PLUGO_LANG__", "cs", 1)
    .replace("__ESP_OS_VARIANT__", "full", 1)
    .replace("/*__DEMO_DEFAULT__*/null", "null", 1)
)
# v3.2: stejně jako extra_script.py — stránka jde do desky zkomprimovaná (gzip)
import gzip
raw = page.encode("utf-8")
gz = gzip.compress(raw, compresslevel=9, mtime=0)
rows = [",".join(str(b) for b in gz[i:i + 32]) for i in range(0, len(gz), 32)]
out = root / "src" / "web_page.h"
out.write_text(
    "#pragma once\n#include <stdint.h>\n#include <stddef.h>\n"
    "static const uint8_t INDEX_HTML_GZ[] = {\n" + ",\n".join(rows) + "\n};\n"
    "static const size_t INDEX_HTML_GZ_LEN = " + str(len(gz)) + ";\n",
    encoding="utf-8",
)
print("web_page.h", len(raw), "bytes, gzip", len(gz))
# stránka pro připojení k Wi‑Fi (česky; anglickou sestaví extra_script.py s PLUGO_LANG=en)
portal = (root / "web" / "portal.html").read_text(encoding="utf-8")
(root / "src" / "portal_page.h").write_text(
    "#pragma once\n#include <pgmspace.h>\nstatic const char PORTAL_HTML[] PROGMEM = R\"PORTAL(" + portal + ")PORTAL\";\n",
    encoding="utf-8",
)
print("portal_page.h", len(portal), "bytes")
