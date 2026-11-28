#!/usr/bin/env python3
import re
import ssl
import socket
import urllib.request


def cert_info(host: str) -> None:
    ctx = ssl.create_default_context()
    with socket.create_connection((host, 443), timeout=15) as sock:
        with ctx.wrap_socket(sock, server_hostname=host) as ssock:
            cert = ssock.getpeercert()
            sans = [x[1] for x in cert.get("subjectAltName", ())]
            cn = dict(x[0] for x in cert.get("subject", ()))
            issuer = dict(x[0] for x in cert.get("issuer", ()))
            print(f"{host}: VERIFY OK")
            print(f"  CN={cn.get('commonName')} issuer={issuer.get('commonName')} ({issuer.get('organizationName')})")
            print(f"  notAfter={cert.get('notAfter')}")
            print(f"  espos in SAN={('espos.nomix.cz' in sans)} nomix in SAN={('nomix.cz' in sans)}")


def page_http_refs(url: str) -> None:
    html = urllib.request.urlopen(url, context=ssl.create_default_context(), timeout=30).read().decode(
        "utf-8", "replace"
    )
    refs = sorted(set(re.findall(r"http://[^\s\"'<>]+", html)))
    print(f"{url}: bytes={len(html)} insecure_http_refs={len(refs)}")
    for r in refs[:10]:
        print(" ", r)


for h in ["espos.nomix.cz", "nomix.cz", "www.nomix.cz"]:
    cert_info(h)
page_http_refs("https://espos.nomix.cz/")
page_http_refs("https://nomix.cz/espos/")
