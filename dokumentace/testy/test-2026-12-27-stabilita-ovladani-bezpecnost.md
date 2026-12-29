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
| Pomalý klient (3 nedokončená spojení) | ⚠️ web neodpovídá > 30 s → ✅ v 3.3.4: první dotaz 4,4 s, pak 0,2 s; automatika běží dál |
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
| ✅ opraveno v 3.3.4 | ~~Pomalý / zlomyslný klient zdrží web i řízení.~~ | Web ve vlastním vlákně (zámek sdíleného stavu), požadavek se čte až s celou hlavičkou, kdo ji nedopošle do 2 s, je odpojen. 6 klientů × 20 dotazů: 0 chyb. |
| ✅ opraveno v 3.3.4 | ~~Token bota Telegramu je v `/api/config` čitelný ze sítě.~~ | Skrytý jako hesla (`tokenSet`). Téma ntfy zůstává vidět — uživatel ho potřebuje pro telefon. HTTPS u zpráv dál bez ověření certifikátu (deska nemá úložiště certifikátů; ověření by při změně certifikátu služby tiše zastavilo poplachy). |
| 🟡 nízká | `/api/state` trvá ~300 ms — při více otevřených stránkách se dotazy řadí. | Zrychlit sestavení stavu, víc přes WebSocket. |
| ℹ️ | WebSocket (port 81) se ve vestavěném prohlížeči aplikace nepřipojí, z curl ano; stránka pak jede přes dotazování. | Ověřit na telefonu. |

## Co se netestovalo

- ESP32, ESP32-S2, ESP32-C3 na hardwaru (jen sestavení).
- Nová čidla na skutečném hardwaru (štítek 🧪 v kartě).
- Dlouhodobý běh (dny) a výpadek napájení během ukládání.

## Druhé kolo — kontrola kódu (28. 12. 2026, verze 3.3.4)

Ověřeno v kódu a opraveno:

1. **Dávkovač** — po 4 dávkách celkem přestal dávkovat až do restartu (místa se neuvolňovala); čas dávky nepřežil přetečení `millis()` (~49 dní). Teď se místa uvolňují, stejné čerpadlo nedostane dvě dávky naráz.
2. **MQTT / Home Assistant** — deska neodebírala `set/…`, takže příkazy z HA nedorazily; stav se navíc vždy posílal jako „vypnuto“ (`to<JsonObject>()` stav smazal); zprávy pro HA (discovery) byly větší než výchozí buffer 256 B a neodešly. Světla mají zvlášť zapnutí a jas, termostat je `climate` s cílovou teplotou z HA, rozvrh a dávkovač jen stav. Nové připojení nejvýš 1× za 10 s (nebrzdí smyčku).
3. **Varianta `ble`** se při uložení přepsala na prázdnou.
4. **I2C takt** — rozšiřovač (PCF8574) přepsal pomalejší takt kvůli BH1750 na 100 kHz.
5. **Displeje** — LCD se každou vteřinu mazal a ST7735 celý přemaloval (problikávání). Teď se přepíše jen změněný text.
6. **Časové pásmo** — dřív napevno středoevropský čas; teď volba v Systém → Čas (18 pásem, výchozí beze změny).
7. **Tiché limity** — paměť po smazaných kartách (časovače pravidel, automatické vypnutí, denní limity, zprávy) se do restartu neuvolňovala, nová pravidla pak potichu nefungovala. Teď se uvolní po každém uložení; editor hlídá max. 8 zpráv a 16 automatických vypnutí / denních limitů.
8. **Plocha** — náhled automatizace z tabule ukazoval starý řádkový zápis („vyber, co ovládat“); teď ukazuje skutečné vstupy a akce. Varování „kolize“ uvnitř jedné automatizace (zapni / vypni ve větvích) zrušeno.
9. Úklid: mrtvá větev ve `writePwm`, `12 : 12`, `.claude/` mimo repozitář.

Ověřeno, že **už neplatí**: duplicitní podmínka v `evalTimedGate` (v kódu jen jednou), ořezávání pravých okrajů karet (na 1440 i 1024 px nic nepřetéká — staré snímky).

Ponecháno: krátké čekání čidel AHT/HTU/SHT (20–80 ms) — web už běží zvlášť, týká se jen automatiky; staré snímky v `dokumentace/` s názvem ESP OS; README a binárky v GitHub Releases.

## Třetí kolo — audit (Antigravity), 28. 12. 2026

Opraveno ve třech skupinách, každá ověřená na desce ESP32-S3 (návrh 12 karet beze změny, 120 souběžných požadavků bez chyby, WebSocket a změny z cizího webu odmítnuté, prázdný OTA bez pádu).

1. **Bezpečnost a pády** (b1c4e7c): topení s vadným čidlem, XSS v polích a grafu, PIN 4000× SHA‑256 + odhlášení, sken jen s PINem, OTA (prázdný POST shazoval desku), atomický zápis návrhu, síť desky se sama neotevře, host jen z tohoto počítače.
2. **Ovládání, čidla, časovače** (ddd97a4): zákmity výstupů 10 Hz, rolety/serva po startu, krokový motor (směr, EN), aktivní‑LOW relé, přetečení `millis()` (časovače, motory, BLE/ESP‑NOW), ovladače ADS1115/HTU21D/NTC/BME280, LED pásek + RGB, ESP‑NOW souběh, limit zpráv, ntfy s diakritikou, portál s PINem, install.html.
3. **Stránka a angličtina**: tažení grafu skupiny světel, editor automatizací nabízí pásky/bzučák/serva/rolety/motory, připomínky údržby vidět vždy, EN lite bez češtiny, mobil (navigace, hlavička, tlačítka 44 px), návrat nahoru při přepnutí pohledu, tlačítka „cvaknout“/„zkusit“, „+ vstup“ nepadá přes blok, bez vnořených tlačítek, hláška nad panely, fokus, smazání karty uklidí odkazy, WebSocket se znovu připojí, ukládání po sobě, chyby desky se ukážou, import nepřepíše Wi‑Fi, čísla podle jazyka.

Nechané na později: analogový kanál (stránka mluví o ADC, deska počítá ve voltech — změna by zasáhla hotové návrhy); položky 24–27 z auditu (párování pravidel s AND, MAX31865, zpětný chod DC motoru v pravidlech, víc pH čidel, rychlost krokáče, DS3231) — každá potřebuje vlastní ověření na hardwaru.

## Čtvrté kolo — audit (Antigravity), 28. 12. 2026 večer

**Bezpečnost:** přetečení pole pinů u analogového multiplexeru (5 pinů do pole pro 4) → pád/boot‑loop; stahování CSV už nedrží zámek stavu (pomalý klient → watchdog → restart); počet špatných PINů přežije restart (RTC paměť), takže restartem nejde nulovat čekání; WebSocket jen ze soukromých IP; webhook URL a skupina ESP‑NOW se bez přihlášení nečtou (při uložení zůstanou); sdílený odkaz a soubor bez otisku PINu a skupiny; OTA s „zbylými“ příznaky z přerušeného nahrávání vyžaduje oprávnění znovu; install.html v hostu bez CDN; NaN z ESP‑NOW / MQTT / JSON se nepropustí (termostat by zamrzl); řídicí znaky ve zprávách escapované.

**Ovládání a čidla:** dávkovač při uložení návrhu během dávky čerpadlo vždy vypne nebo nechá doběhnout (dřív mohl běžet do vyčerpání nádrže) a po startu je vypnutý i aktivní‑LOW; MQTT se připojuje bez zámku (nedostupný server nezamrazí web) a s rostoucí pauzou; zámek stavu i při startu desky, přihlášení a zápisu do deníku; PCF8574/8575 se zapisuje jen při změně a ne během měření BH1750 (relé necvaká 10×/s), bere piny z karty I2C sběrnice; I2C se najde i když první prvek je TM1637; ST7735 a paralelní LCD nejsou na I2C, druhé piny TM1637/SPI se neztrácí a hlídají se kolize; ESP32 bez RGB: světlo bez pinu se nemění na RGB; LED pásek (přehled, piny včetně GPIO 48, pořadí barev, náhled, 25 Hz animace, vlastník pásku); MUX EN aktivní v LOW; ADS1115 nejvýš 2× za s; BME280 se po výpadku znovu najde; DS3231 1× za 10 s a 12h režim; reset návrhu bez souběhu s ukládáním; čítač do 255; termostat při krmení hlásí vypnuto; Wi‑Fi s chybným JSON vrátí 400; I2C adresa ADS/PCF se po načtení ukáže.

**Stránka:** okno s PINem se při hledání Wi‑Fi neopakuje (a samo se neotevře), portál umí PIN i při hledání sítí, 429 „zpráva se odesílá“ se nehlásí jako PIN, krmení a simulace ukážou chybu, prázdný PIN se neodešle, okno PINu drží fokus; lišta Přidat a náhled OLED nezajíždějí pod hlavičku; panel „Tak“ bez vodorovného posuvníku a nezačíná pod hlavičkou; krok 2 průvodce začne nahoře; dávkovač v grafu má pole „Množství (ml)“; smazání karty uklidí i když/tak/jinak a panely; mobil: připomínky, 44 px tlačítka na kartách, větší zaškrtávátka, názvy v „Dnešek“, „pH pH“; desetinná tečka v angličtině; install.html: vysvětlivka mimo zaškrtávátko, „Smazat paměť“ se znovu povolí.

Nechané: větový editor záměrně nenabízí LED pásek (barvu věta nastavit neumí — jde přes graf); psaní ve větě skryje „Teď“ do opuštění pole; Telegram/webhook TLS bez ověření certifikátu a ESP‑NOW bez šifrování (známé omezení); BLE provisioning (vypnutý); analogový kanál „přímý GPIO“ a outMin/outMax v editoru; sdílení UART pinů mezi kartami.

## Páté kolo — audit 3.3.6 (Antigravity), 29. 12. 2026

**Bezpečnost:** CSV se čte po kouscích pod zámkem a posílá bez něj (soubor mezi kousky zavřený, žádný ukazatel do návrhu, zkrácené čtení nepošle paměť, odpojený klient ukončí stahování); Host/Origin s veřejnou IPv6 odmítnut (povoleno jen ::1, fe80::, fc00::/7); hledání Wi‑Fi/BLE/ESP‑NOW/I2C s PINem jen přihlášeným a nikdy z cizího webu (Sec-Fetch-Site, Origin); ntfy téma a vlastní server se bez přihlášení nečtou; při nedostatku paměti se návrh neuloží místo tichého smazání skrytých tajemství.

**Firmware:** pořadí barev LED pásku jde změnit; pravidlo „zapni/vypni“ u PWM světla a „ticho“ u bzučáku na desce funguje; změna zapojení (aktivní v LOW, expandér, kanál, sběrnice, adresa I2C, režim motoru, piny MUX/SPI) se projeví hned; smazání expandéru za dávky vypne čerpadlo; přestavba expandéru nesepne výstupy aktivní v LOW (stav se přenáší); MQTT překládá jméno serveru v samostatné úloze (DNS nezastaví automatiku), po změně nastavení se nepřihlásí do odpojeného klienta; OLED init jen pro SSD1306; ADS1115 cache podle adresy a kanálu; SPI displej a MAX318xx si se sběrnicí drží piny, MISO a CS SPI se hlídají; servo úloha stojí po celou přestavbu PWM; cyklovač bez vstupu necykluje; OLED bez živých dat nepadá.

**Stránka:** uzel „Tak“ po změně karty nastaví platnou akci (dávkovač „nadávkuj ml“, bzučák „zahraj“), ukáže ml a stupně, servo i dávka se hned překreslí; skrytý webhook jde vyzkoušet z desky; zrušení skupiny ESP‑NOW; přepnutí služby zpráv smaže staré příznaky; kontrola pinů jako na desce (TM1637/ST7735 pin2, SPI, MUX); pixel strip v simulaci s jasem a efekty, pin 48 v průvodci, kolize s deskovou LED; I2C sken podle desky; výběr pinů jen vhodných (analog, ne „jen vstup“); import zálohy podle čipu desky, se skrytými tajemstvími, panely a kontrolou uložení; PIN v portálu (bez okna při načtení, špatný PIN se nezkouší znovu), okno PINu bez výjimky při výpadku a Escape nezavře panel pod ním; hlavička měřená i po načtení stavu; panel „Tak“ pod hlavičkou; anglické „zahraj/ticho/zastav/svoje“; počet LED při psaní neztratí kurzor; OLED X/Y pro 3 číslice; Ovládání až 12 tlačítek; mobil 44 px; install.html zaškrtne návrh ze souboru.

Nechané: inline ovládání LED pásku na Přehledu, výběr SDA u OLED/expandéru a GPIO u analogového kanálu v editoru, TLS bez ověření (Telegram/webhook), ESP‑NOW bez šifrování, BLE provisioning, nešifrované FTP v lokálním skriptu.

## Šesté kolo — dodělání odložených věcí, 29. 12. 2026 (verze 3.3.7)

Bezpečnost:
- **HTTPS u zpráv ověřuje certifikát** (Telegram, ntfy, webhook) — malý balík 17 hlavních kořenových autorit (`firmware/certs`, `scripts/make-cert-bundle.py`, 6,9 kB). Adresy v domácí síti (Home Assistant s vlastním certifikátem) bez ověření. Na desce: telegram, ntfy, Discord, Slack, IFTTT, Nabu Casa, Outlook projdou; prošlý, podepsaný sám sebou, cizí kořen i špatné jméno (badssl.com) deska odmítne. Výjimka: ESP32-C3 se 4 MB a OTA (ověření má 78 kB a nevejde se) — C3 s Bluetooth ho má.
- **Starší chyba:** HTTPS na S3 nešlo vůbec (nedostatek souvislé paměti, „SSL – Memory allocation failed“). Historie grafů zabírala 24 kB v jednom bloku — teď body v 16 bitech (12 kB); největší volný blok 23–31 kB, odeslání projde, paměť po 7 spojeních stabilní. Naráz jen jedno odeslání.
- **ESP‑NOW ve skupině podepsané** (HMAC-SHA256 heslem skupiny, počítadlo proti opakování) — cizí deska nepodvrhne hodnotu čidla. Bez skupiny beze změny (kompatibilní se staršími deskami); ve skupině musí mít všechny desky 3.3.7+.
- **Wi‑Fi přes Bluetooth** (zatím vypnuté ve firmwaru): jen v režimu nastavení, prvních 10 minut a s PINem; zápis ve smyčce, ne ve vlákně BLE.
- **Nahrávací skript** posílá přes FTPS (TLS, ověřený řetězec, jméno hostingu).

Deska:
- Víc karet z jednoho UART čidla (PZEM výkon + napětí) na stejných pinech — stránka už nehlásí kolizi; jiný typ na stejných pinech deska nečte.
- Vyhlazení pH po pinech (dvě pH čidla se dřív nulovala), pól u východu slunce, počítadlo deníku 32 bitů.
- Servo „uvolnit po dojetí“ se po startu neuvolní dřív, než dojede; „po zapnutí vypnuto“ i u DC motoru.
- SHT4x se hledá dřív než INA219 (obě 0x44/0x45).
- DS3231: přednost má čas z internetu, DS3231 se podle něj 1× za hodinu seřídí (dřív platil rozjetý čas navždy).
- Krokový motor jede nastavenou rychlostí (dřív při 10 000 kroků/s jen ~6 700).
- MAX31865 hlásí přerušený / zkratovaný drát (dřív se chyba před každým čtením smazala).
- Páry „podmínka → akce“ jen u kroku bez vlastní spojky nebo s „a“ — krok s NEBO/XOR se vyhodnotí jako hradlo (deska, simulace, editor).

Stránka:
- Analogový kanál ve voltech (vstup min/max V, „ukáže při“ min/max); přímý GPIO deska opravdu čte; staré návrhy 0–4095 se přepočtou.
- SDA u OLED a expandéru.
- LED pásek na ploše: podoba „Barva“ s barvou, jasem a režimem (dřív vždy kompaktní bez ovládání).
- Psaní ve větě nechá „Teď: Platí / Neplatí“.
- Zpět / Znovu: když se krok do desky neuloží, stránka i historie zůstanou, jak byly.
