# Test stability, ovládání a bezpečnosti — 27. 12. 2026 (verze 3.3.0 → 3.3.1)

Testováno na ESP32-S3 (deska na stole) a na ukázce stránky v prohlížeči.

## Výsledek v kostce

| Oblast | Výsledek |
|---|---|
| Automatické testy logiky (7 sad) | ✅ vše prošlo |
| Všech 104 předvoleb karet: přidat, otevřít nastavení, plocha, zapojení, kontrola návrhu | ✅ bez chyby |
| Proklikání všech tlačítek ve všech částech stránky (~230 kliknutí) | ✅ žádná chyba v konzoli |
| Import poškozených souborů návrhu (16 druhů) | ⚠️ 1 pád → **opraveno** |
| Podstrčený kód v názvech a číslech karet (XSS) | ⚠️ 21 míst → **opraveno** |
| Zátěž desky: 200 dotazů za sebou | ✅ 0 chyb, medián 316 ms |
| 8 souběžných klientů × 25 dotazů | ⚠️ 2 z 200 vypršely (15 s) — deska obsluhuje jeden dotaz po druhém |
| Poškozené požadavky (prázdné, neplatný JSON, 70 kB, 5000× vnoření, `../` v cestě) | ✅ vše odmítnuto, návrh beze změny, bez restartu |
| Pomalý klient (3 nedokončená spojení) | ⚠️ web neodpovídá > 30 s — **zatím neopraveno** |
| Paměť po testu | ✅ 68,6 kB → 67,9 kB volné, bez restartu |

## Nalezené a opravené chyby (3.3.1)

1. **Heslo Wi‑Fi a MQTT šlo přečíst** z `GET /api/config` (kdokoli v síti nebo cizí web).
   Deska ho teď stránce neposílá (`passSet: true`), prázdné heslo u stejné sítě = beze změny.
2. **Cizí web mohl desku ovládat a číst** (CORS `*`, žádná kontrola původu):
   přepnout výstupy, smazat návrh, **nahrát cizí firmware** přes `/api/ota`.
   Teď: bez CORS, změny (POST) jen ze stránky desky (hlavička Origin), OTA z cizí stránky se nezapíše.
3. **DNS rebinding** (cizí doména přesměrovaná na desku): API přijímá jen Host = IP, `*.local`,
   jednoslovné jméno nebo domácí domény (`.lan`, `.home`, `.fritz.box`…).
4. **XSS:** čísla z importovaného souboru / návrhu od AI se vkládala do stránky bez úpravy (21 polí). Opraveno v `numField` a termostatu.
5. **Import:** soubor s `null` v seznamu prvků shodil stránku. Teď hláška „poškozený seznam prvků“.

Ověřeno na desce: cizí Origin → 403, stránka desky → funguje (uložení z deníku OK), cizí Host → 403, `plugo.local` → 200.

## Otevřené nálezy (potřebují rozhodnutí)

| Závažnost | Nález | Návrh |
|---|---|---|
| ✅ opraveno v 3.3.2 | ~~Wi‑Fi síť desky „Plugo-XXXX“ byla otevřená bez hesla.~~ | Po nastavení domácí Wi‑Fi má heslo (vlastní, jinak heslo domácí Wi‑Fi). Když domácí síť 3 min nejde, otevře se kvůli novému nastavení. |
| ✅ opraveno v 3.3.3 | ~~Žádné přihlášení.~~ | Volitelný PIN (4–8 číslic) pro všechny změny včetně OTA; prohlížení bez PINu; 5 špatných pokusů = čekání 30 s a déle; zapomenutý PIN = nahrát návrh přes USB. Ověřeno na desce. |
| 🟠 střední | Pomalý / zlomyslný klient zdrží web i řízení (web a automatika běží v jedné smyčce). | Web do vlastní úlohy, nebo kratší časové limity. |
| 🟡 nízká | Tokeny upozornění (Telegram, ntfy) jsou v `/api/config` čitelné ze sítě. | Skrýt jako hesla. |
| 🟡 nízká | `/api/state` trvá ~300 ms — při více otevřených stránkách se dotazy řadí. | Zrychlit sestavení stavu, víc přes WebSocket. |
| ℹ️ | WebSocket (port 81) se ve vestavěném prohlížeči aplikace nepřipojí, z curl ano; stránka pak jede přes dotazování. | Ověřit na telefonu. |

## Co se netestovalo

- ESP32, ESP32-S2, ESP32-C3 na hardwaru (jen sestavení).
- Nová čidla na skutečném hardwaru (štítek 🧪 v kartě).
- Dlouhodobý běh (dny) a výpadek napájení během ukládání.
