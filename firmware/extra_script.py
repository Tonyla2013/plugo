Import("env")
from pathlib import Path

root = Path(env["PROJECT_DIR"])
repo = root.parent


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
    page = html.replace("/*__LOGIC__*/", strip_export(logic), 1).replace("__ESP_OS_MODE__", "device", 1)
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
    print("ESP OS page", len(raw), "B, gzip", len(gz), "B")


def write_bake():
    baked = root / "baked.json"
    project = repo / "host" / "project.json"
    default = repo / "shared" / "default.json"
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
write_bake()
