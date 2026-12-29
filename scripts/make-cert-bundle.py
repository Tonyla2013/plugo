"""Kořenové certifikáty pro ověřování HTTPS u zpráv (Telegram, ntfy, webhooky).

Vstup: firmware/certs/*.pem (jen hlavní kořeny: Let's Encrypt, Google, Amazon, DigiCert,
GoDaddy/Starfield, GlobalSign, Sectigo, Microsoft). Výstup: firmware/src/cert_bundle.h
(kompaktní balík ESP-IDF: jen jméno a veřejný klíč, ~7 kB — vejde se i do ESP32-C3).

Spuštění: python scripts/make-cert-bundle.py <cesta k gen_crt_bundle.py z frameworku>
"""
import os, subprocess, sys, tempfile

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
certs = os.path.join(root, "firmware", "certs")
tool = sys.argv[1]
with tempfile.TemporaryDirectory() as tmp:
    subprocess.check_call([sys.executable, tool, "-q", "-i", certs], cwd=tmp)
    data = open(os.path.join(tmp, "x509_crt_bundle"), "rb").read()
names = sorted(f[:-4] for f in os.listdir(certs) if f.endswith(".pem"))
out = ["// Vygenerováno scripts/make-cert-bundle.py — neupravovat ručně.",
       "// Kořeny: " + ", ".join(names),
       "#pragma once", "#include <stdint.h>", "#include <stddef.h>",
       "static const uint8_t kCertBundle[] = {"]
for i in range(0, len(data), 20):
    out.append("  " + ", ".join("0x%02x" % b for b in data[i:i + 20]) + ",")
out += ["};", "static const size_t kCertBundleLen = sizeof(kCertBundle);", ""]
open(os.path.join(root, "firmware", "src", "cert_bundle.h"), "w", encoding="utf-8", newline="\n").write("\n".join(out))
print(len(data), "B,", len(names), "kořenů")
