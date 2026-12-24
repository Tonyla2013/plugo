#!/usr/bin/env python3
"""Upload ESP OS demo to nomix FTP (espos subdomain + nomix.cz/espos/)."""
from __future__ import annotations

import base64
import ssl
import sys
import urllib.error
import urllib.request
from pathlib import Path
from xml.etree import ElementTree as ET
from ftplib import FTP

SITE_XML = Path(r"C:\Users\tonyl\AppData\Roaming\FileZilla\sitemanager.xml")
LOCAL_DIR = Path(r"H:\esp32 os\Hosting\espos")
FILES = ["index.html", ".htaccess", "install.html", "esptool.js", "esptool-LICENSE.txt"]


def firmware_files():
    """Binárky z scripts/make-release.ps1 (firmware/manifest.json + firmware/<čip>/*.bin)."""
    base = LOCAL_DIR / "firmware"
    if not base.is_dir():
        return []
    return sorted(p.relative_to(LOCAL_DIR).as_posix() for p in base.rglob("*") if p.is_file())


def upload_tree(ftp: FTP, remote_root: str, names) -> None:
    for name in names:
        folder, _, leaf = name.rpartition("/")
        ensure_dir(ftp, remote_root + ("/" + folder if folder else ""))
        upload_file(ftp, LOCAL_DIR / name, leaf)


def ftp_creds():
    tree = ET.parse(SITE_XML)
    srv = tree.getroot().find("Servers/Server")
    host = srv.findtext("Host")
    user = srv.findtext("User")
    password = base64.b64decode(srv.find("Pass").text).decode("utf-8")
    return host, user, password


def ensure_dir(ftp: FTP, path: str) -> None:
    parts = [p for p in path.strip("/").split("/") if p]
    ftp.cwd("/")
    for part in parts:
        try:
            ftp.cwd(part)
        except Exception:
            ftp.mkd(part)
            ftp.cwd(part)


def upload_file(ftp: FTP, local: Path, remote_name: str) -> None:
    with local.open("rb") as f:
        ftp.storbinary(f"STOR {remote_name}", f)
    size = ftp.size(remote_name)
    print(f"  uploaded {remote_name} ({size} bytes)")


def verify(url: str) -> None:
    ctx = ssl.create_default_context()
    try:
        req = urllib.request.Request(url, method="HEAD")
        with urllib.request.urlopen(req, context=ctx, timeout=30) as resp:
            print(f"VERIFY OK {url} -> {resp.status}")
    except Exception as e:
        # some hosts reject HEAD; try GET
        try:
            with urllib.request.urlopen(url, context=ctx, timeout=30) as resp:
                print(f"VERIFY OK {url} -> {resp.status} len={len(resp.read(64))}")
        except Exception as e2:
            print(f"VERIFY FAIL {url}: {e2}")
            raise


def main() -> int:
    host, user, password = ftp_creds()
    for name in FILES:
        if not (LOCAL_DIR / name).is_file():
            print(f"missing local file: {name}", file=sys.stderr)
            return 1

    ftp = FTP(host, timeout=120)
    ftp.login(user, password)
    print(f"logged in {host} as {user}")

    fw = firmware_files()
    if not fw:
        print("POZOR: Hosting/espos/firmware chybí — spusť scripts/make-release.ps1, jinak instalace z webu nepůjde")

    targets = ["/espos", "/www/espos"]
    for remote in targets:
        print(f"-> {remote}")
        upload_tree(ftp, remote, FILES + fw)

    # keep accidental /ESPos in sync if present
    try:
        ftp.cwd("/")
        ftp.cwd("ESPos")
        print("-> /ESPos (sync)")
        upload_tree(ftp, "/ESPos", FILES + fw)
    except Exception as e:
        print(f"skip /ESPos: {e}")

    ftp.quit()

    print("\nTLS checks:")
    for url in [
        "https://espos.nomix.cz/",
        "https://nomix.cz/espos/",
        "https://www.nomix.cz/espos/",
    ]:
        verify(url)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
