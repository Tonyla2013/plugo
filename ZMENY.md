# Změny

## Připravuje se (zatím nevydáno)

Doplněné moduly ze sady KY. Firmware ověřený na ESP32-S3 jen tím, že se sestaví a deska s ním běží (návrh zůstal). Samotné moduly nebyly zapojené — **na hardwaru neověřeno**, karty jsou označené „neověřeno“.

### Nové karty
- **IR přijímač (KY-022)** — tlačítka z dálkového ovládání (protokol NEC). Karta ukazuje kód drženého tlačítka (jinak −1), v nastavení je poslední přijatý kód (adresa + tlačítko). Automatizace „když Dálkové ovládání = 22“.
- **IR vysílač (KY-005)** — spínač, který po zapnutí jednou pošle kód NEC (nosná 38 kHz z pinu, ~68 ms). Kód se zadá ručně nebo tlačítkem „Vzít poslední kód z IR přijímače“; „Poslat teď“ ho pošle hned.
- **Tep (KY-039)** — údery za minutu z prstu; deska vzorkuje čidlo 50× za sekundu. Na pokusy, ne jako zdravotní přístroj.
- **Hlasitost (KY-037 / KY-038)** — výstup AO, rozkmit zvuku za 30 ms jako 0–100 % (citlivost nastavitelná). Dřív šlo jen tlesknutí ano/ne.
- **Zvuk – tlesknutí (KY-037 / KY-038)** — výstup DO jako vlastní druh karty s vlastním zapojením a texty.
- **Joystick (KY-023)** — každá osa je karta −100…100 % s mrtvou zónou kolem středu a volbou „Obrátit směr“; stisk páčky je karta Tlačítko.
- **Teploměr NTC (KY-013 / KY-028)** — u NTC karty nová volba „Zapojení termistoru“: NTC k GND (PH-4502C) nebo NTC k 3V3 (KY-013, analogový výstup KY-028). Dřív KY-013/KY-028 ukazovaly nesmysl, protože výpočet počítal jen s jedním zapojením.
- **Relé KY-019 (5 V)** — předvolba s vlastním obrázkem zapojení (5 V na modul, signál 3,3 V z pinu přes tranzistor modulu) a upozorněním, že relé s cívkou 03VDC na 5 V nepatří.

### Opraveno
- Obecné zapojení relé ukazovalo VCC → 5V u každého relé. Teď VCC → 3V3 s poznámkou „podle cívky relé (03VDC → 3V3, 05VDC → 5V)“ — relé s cívkou 3 V by na 5 V shořelo.

## 3.3.7 — 29. 12. 2026

Dodělání všeho, co zůstalo „na později“ z předchozích auditů. Ověřeno na ESP32-S3 (návrh, Wi‑Fi i záznamy po nahrání zůstaly); ostatní čipy jen sestavené.

### Bezpečnost
- **Zprávy přes HTTPS ověřují certifikát serveru** (Telegram, ntfy, webhook). Dřív bez ověření — kdo by se dostal „mezi“ desku a internet, mohl přečíst token Telegramu nebo adresu webhooku. Deska má malý balík 17 hlavních kořenových autorit (Let's Encrypt, Google, Amazon, DigiCert, GoDaddy/Starfield, GlobalSign, Sectigo, Microsoft) — 6,9 kB, zdroj ve `firmware/certs`, generuje `scripts/make-cert-bundle.py`. Adresy v domácí síti (např. Home Assistant s vlastním certifikátem) se neověřují.
  - Ověřeno na desce: Telegram, ntfy, Discord, Slack, IFTTT, Nabu Casa a Outlook projdou; prošlý certifikát, certifikát podepsaný sám sebou, cizí kořen i špatné jméno serveru deska odmítne.
  - Výjimka: **ESP32-C3 se 4 MB flash** (s aktualizací přes Wi‑Fi) — ověření má 78 kB a nevejde se, zůstává bez ověření. ESP32-C3 s Bluetooth ho má.
- **Oprava staré chyby: HTTPS zprávy na ESP32-S3 vůbec neodcházely** — deska neměla dost souvislé paměti („SSL – Memory allocation failed“). Historie grafů zabírala 24 kB v jednom bloku; body jsou teď v 16 bitech (12 kB, přesnost na 3 platné číslice stačí pro graf). Naráz se odesílá jen jedna zpráva.
- **ESP‑NOW ve skupině je podepsané** (HMAC-SHA256 heslem skupiny + počítadlo proti opakování) — cizí deska v dosahu už nepodvrhne hodnotu čidla (třeba teplotu, podle které topí termostat). Hodnoty samotné šifrované nejsou. Bez skupiny se nic nemění a funguje i se staršími deskami; **ve skupině musí mít všechny desky 3.3.7 nebo novější.**
- **Nastavení Wi‑Fi přes Bluetooth** (ve firmwaru zatím vypnuté) přijme novou síť jen v režimu nastavení, prvních 10 minut po startu a s PINem desky, je-li nastavený.
- Nahrávací skript webu posílá přes šifrované FTPS.

### Deska
- **Krokový motor** jede nastavenou rychlostí — dřív při 10 000 krocích/s jen asi 6 700.
- **MAX31865 (PT100/PT1000)** hlásí přerušený nebo zkratovaný drát — dřív se chyba před každým čtením smazala a karta ukazovala nesmyslnou teplotu.
- **DS3231:** přednost má čas z internetu a DS3231 se podle něj jednou za hodinu seřídí. Dřív měl přednost DS3231 a nikdy se neseřídil — rozjeté hodiny platily navždy.
- **Dvě pH čidla** se navzájem nenulují (vyhlazení má každé své).
- **SHT4x a INA219** na stejné adrese 0x44/0x45 — SHT4x se hledá první, INA219 mu adresu nezabere.
- **Víc karet z jednoho UART čidla** (např. PZEM: výkon i napětí) může sdílet stejné piny; jiný typ čidla na stejných pinech deska nečte.
- **Pravidla:** krok s vlastní spojkou NEBO / XOR se vyhodnotí jako hradlo. Dřív se při stejném počtu podmínek a akcí rozdělil na páry a spojka se ztratila. Starší pravidla bez spojky u kroku fungují jako dřív.
- Servo s „uvolnit po dojetí“ se po startu neuvolní dřív, než dojede.
- „Po zapnutí desky vypnuto“ jde zapnout i u DC motoru (po výpadku proudu se sám nerozjede).
- Drobnosti: výpočet východu slunce u pólu, počítadlo deníku nepřeteče.

### Stránka
- **Analogový kanál ve voltech:** vstup min/max (V) a co karta ukáže při min/max. Dřív stránka mluvila o číslech převodníku 0–4095, deska počítala ve voltech a „výstup min/max“ se vůbec neuložil. Volba „přímý GPIO“ teď na desce opravdu čte. Staré návrhy se přepočtou samy.
- **LED pásek na ploše** má podobu „Barva“ s volbou barvy, jasu a režimu (svítí / bliká / dýchá / vypnuto). Dřív byla karta vždy kompaktní bez ovládání.
- U OLED displeje a I2C expandéru jde vybrat i pin SDA (dřív jen SCL).
- Při psaní čísla ve větě zůstane řádek „Teď: Platí / Neplatí“.
- **Zpět / Znovu:** když se krok do desky neuloží, stránka i historie zůstanou, jak byly. Dřív stránka ukazovala vrácený návrh, zatímco deska jela dál s novým.

Podrobný zápis testů: [dokumentace/testy/test-2026-12-27-stabilita-ovladani-bezpecnost.md](dokumentace/testy/test-2026-12-27-stabilita-ovladani-bezpecnost.md).
