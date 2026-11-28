ESP OS — statická ukázka pro hosting
====================================

Složka espos/ obsahuje index.html (kompletní UI + ukázkový návrh) a .htaccess
(HTTP → HTTPS). Funguje bez PHP/Node: karty, křivky, automatizace, uložení
v localStorage prohlížeče.

Živé ukázky (HTTPS, Let's Encrypt):
  https://espos.nomix.cz/
  https://nomix.cz/espos/
  https://www.nomix.cz/espos/

FTP rozložení:
  /espos/        → subdomain espos.nomix.cz
  /www/espos/    → cesta na hlavní doméně nomix.cz/espos/

Lokálně / znovu nahrát:
  1) node scripts/bake-hosting.mjs
  2) Nahraj Hosting/espos/index.html (+ .htaccess) do /espos/ a /www/espos/
     (nebo: python Hosting/_upload_espos.py)

Obnovení ukázky v prohlížeči: Systém → Obnovit ukázkový návrh.
