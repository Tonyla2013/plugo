import fs from "node:fs";

const logic = fs.readFileSync(new URL("./logic.mjs", import.meta.url), "utf8")
  .split(/\r?\n/)
  .map((line) => (line.startsWith("export ") ? line.slice(7) : line))
  .join("\n");
let html = fs.readFileSync(new URL("../firmware/web/template.html", import.meta.url), "utf8");
html = html.replace("/*__LOGIC__*/", logic).replace("__ESP_OS_MODE__", "host").replace("/*__DEMO_DEFAULT__*/null", "null");
const match = html.match(/<script>([\s\S]*)<\/script>/);
if (!match) throw new Error("script nenalezen");
if (match[1].includes("</script>")) throw new Error("script obsahuje zaviratko");
fs.writeFileSync(new URL("./.page-check.js", import.meta.url), match[1]);
console.log("script", match[1].length);
