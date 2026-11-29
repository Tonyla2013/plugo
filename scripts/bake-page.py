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
    .replace("/*__DEMO_DEFAULT__*/null", "null", 1)
)
out = root / "src" / "web_page.h"
out.write_text(
    '#pragma once\nstatic const char INDEX_HTML[] = R"HTML(\n' + page + '\n)HTML";\n',
    encoding="utf-8",
)
print("web_page.h", len(page), "bytes")