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
    (root / "src" / "web_page.h").write_text(
        "#pragma once\nstatic const char INDEX_HTML[] = R\"HTML(\n" + page + "\n)HTML\";\n",
        encoding="utf-8",
    )
    print("ESP OS page", len(page), "B")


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
