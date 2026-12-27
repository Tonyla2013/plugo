# Plugo – co chybí: čidla a funkce (návrh, 27. 12. 2026)

Stav: Plugo má 83 předvoleb (teplota, vlhkost, světlo, vzdálenost, CO₂ SCD40, pH, TDS, váha, průtok, proud INA219, plyn MQ, displeje, servo, krokový motor, roleta, dávkovač, bzučák, zprávy ntfy/Telegram/webhook, MQTT s Home Assistant, ESP‑NOW, motohodiny, východ/západ slunce).
Hodnocení: ★★★ = velký užitek / málo práce, ★ = až později.

## 1. Chybějící čidla

### Voda a akvárium (naše hlavní oblast)
| Čidlo | Co měří | Připojení | Proč | Priorita |
|---|---|---|---|---|
| **ORP sonda** (DFRobot Gravity, analog) | redox −2000…2000 mV | ADC jako pH | kvalita vody, ozón; stejný princip jako pH → skoro hotové | ★★★ |
| **EC / vodivost** (DFRobot Gravity EC) | µS/cm, salinita | ADC + teplotní kompenzace | mořská akvária, hydroponie; TDS už máme → přidat jednotky EC/salinita | ★★★ |
| **Rozpuštěný kyslík** (DFRobot Gravity DO) | mg/l | ADC, kalibrace 1–2 body | ryby, jezírko; sonda se musí udržovat | ★★ |
| **Tlakový snímač hladiny 0–5 V** | výška vody v cm | ADC (dělič na 3,3 V) | spolehlivější než ultrazvuk v nádrži/studni | ★★★ |
| **Bezkontaktní hladina XKC‑Y25** | voda ano/ne přes stěnu | GPIO | doplňování bez zásahu do nádrže; = binární čidlo, jen předvolba | ★★★ |
| **Optické čidlo hladiny (IR)** | voda ano/ne | GPIO | přesné doplňování (ATO), používá AquaPi | ★★ |
| **A02YYUW / JSN‑SR04T** | vzdálenost, vodotěsné | UART / trig‑echo | hladina v sudu/studni venku | ★★ |

### Vzduch a prostředí
| Čidlo | Co měří | Připojení | Priorita |
|---|---|---|---|
| **SHT4x (SHT40/41/45)** | teplota, vlhkost – nástupce SHT31 | I2C 0x44 | ★★★ (skoro stejný kód jako SHT31) |
| **BMP280 / BMP388** | tlak (bez vlhkosti) | I2C | ★★★ (levné, často zaměňované s BME280) |
| **SCD41** | CO₂ NDIR | I2C 0x62 – stejné jako SCD40 | ★★★ jen předvolba |
| **Senseair S8** | CO₂ NDIR | UART | ★ |
| **PMS5003 / PMS7003** | prach PM1/2,5/10 | UART, 5 V ~100 mA | ★★ |
| **SEN55** | prach + VOC + NOx + T/RH | I2C | ★ (dražší, vše v jednom) |
| **SGP41 / ENS160** | VOC/NOx index (ne skutečné CO₂!) | I2C | ★★ |
| **BME680/688** | T, RH, tlak, VOC | I2C | ★ |
| **VEML6075 / LTR390** | UV index | I2C | ★★ (skleník, terárium – UV zářivky stárnou) |
| **TSL2591** | světlo s velkým rozsahem | I2C | ★ |

### Teplota „na drsno“
| Čidlo | Rozsah | Připojení | Priorita |
|---|---|---|---|
| **MAX31865 + PT100/PT1000** | přesně −200…+600 °C | SPI | ★★ (bojler, kotel, udírna) |
| **MAX31855 + termočlánek K** | až ~1300 °C | SPI | ★★ (pec, gril); MAX6675 je ukončený |
| **MLX90614** | bezkontaktní IR teplota | I2C | ★ |

### Energie
| Čidlo | Co měří | Pozor | Priorita |
|---|---|---|---|
| **PZEM‑004T v3** | napětí, proud, výkon, kWh, cos φ | síť 230 V – jen pro kvalifikované | ★★★ (z výroby kalibrovaný) |
| **INA226 / INA3221** | DC proud/napětí, 3 kanály | I2C | ★★ (solár, baterie) |
| **SCT‑013** (klešťový) | AC proud bez zásahu | nutný zatěžovací odpor, kalibrace | ★ |
| **ACS712** | proud analogově | 5 V výstup → dělič | ★ |

### Počasí a zahrada (máme čítač pulzů → jen předvolby + přepočet)
| Čidlo | Jak | Priorita |
|---|---|---|
| **Srážkoměr s překlápěcí miskou** | pulz = 0,33 mm (podle typu) | ★★★ |
| **Anemometr** | Hz × 0,33 = m/s (podle typu) | ★★★ |
| **Směrovka větru** | odporový dělič → ADC → světová strana | ★★ |
| **Kapacitní vlhkost půdy v2.0** | ADC (máme „soil“) → kalibrace sucho/mokro průvodcem | ★★ |

### Ostatní
| Čidlo | Využití | Priorita |
|---|---|---|
| **MPU6050** | náklon, otřesy (pračka dokončila, otevřené okno) | ★ |
| **RC522 / PN532 (RFID/NFC)** | přístup čipem, „domů/odchod“ | ★ |
| **IR přijímač/vysílač** | ovládat klimatizaci/TV, ovladač jako vstup | ★★ |
| **LD2410** (radar se vzdáleností) | přítomnost + vzdálenost osoby (UART) | ★★ (máme radar jen ano/ne) |

## 2. Nové funkce a postupy (pohled inženýra)

### Bezpečnost a spolehlivost
1. **Bezpečný stav po restartu** – u každého výstupu volba „po zapnutí desky: vypnuto / jako před restartem / podle automatizace“. Topení a čerpadla nesmí po výpadku samy naskočit. ★★★
2. **Hlídací pes (watchdog)** – deska se sama restartuje, když zamrzne; v Hlášení „restart kvůli zamrznutí“. ★★★
3. **Kontrola věrohodnosti čidla** – hodnota se nemění X minut (zaseklé), skok mimo fyziku (teplota vody +5 °C za minutu), mimo rozsah → karta „čidlo nevěrohodné“ + automatizace přejde do bezpečného stavu. ★★★
4. **Denní limit pro čerpadla a dávkování** – „nejvýš 2 litry / 15 minut chodu za den“ (ochrana proti zaplavení při vadném plováku). ★★★
5. **Dvojité čidlo hladiny** – doplňuj jen když souhlasí plovák i druhé čidlo; při neshodě zastav a pošli zprávu. ★★

### Akvárium a zahrada
6. **Režim krmení / údržby** – jedno tlačítko: filtr a proudová čerpadla stop na 10 min, pak samo zpět (na kartě odpočet). ★★★
7. **Režim dovolená** – jiný rozvrh světel/krmení, zprávy častěji. ★★
8. **Simulace počasí pro světla** – mraky (náhodné stmívání), bouřka (záblesky), měsíční svit v noci podle fáze Měsíce. ★★
9. **Teplotní kompenzace pH/EC/TDS** – automaticky z DS18B20 ve vodě (TDS už částečně). ★★
10. **Průvodce kalibrací** – pH/ORP/EC/vlhkost půdy krok za krokem („ponoř do roztoku 7,0, počkej, až se hodnota ustálí, klikni“), s datem poslední kalibrace a připomínkou. ★★★
11. **Výpočet VPD** pro skleník z teploty a vlhkosti, **rosný bod** (riziko plísně). ★★

### Řízení
12. **PID regulace** – plynulé topení/chlazení/CO₂ podle pH místo zapni‑vypni (menší kmitání, šetří relé). U relé pomalé PWM (perioda 1–5 min). ★★
13. **Rampy a doběhy obecně** – plynulý rozjezd ventilátoru/čerpadla (už máme u světel a serva). ★
14. **Scény** – „Večer“, „Noc“, „Krmení“ – více karet najednou jedním klepnutím nebo časem. ★★

### Údržba a přehled
15. **Připomínky údržby** – „vyměnit filtr za 30 dní“, „kalibrace pH před 60 dny“, s potvrzením hotovo. ★★★
16. **Spotřeba a cena** – výkon spotřebiče × motohodiny = kWh a Kč za den/měsíc (bez měřiče, odhadem). ★★
17. **Export záznamů do CSV/Excelu** a týdenní souhrn zprávou. ★★

## 3. Doporučené pořadí (první vlna)
1. Bezpečný stav po restartu + watchdog (bezpečnost, málo práce)
2. ORP + EC (stejná cesta jako pH/TDS) a předvolby: SHT4x, BMP280, SCD41, XKC‑Y25, srážkoměr, anemometr
3. Režim krmení/údržby + denní limit čerpadel
4. Průvodce kalibrací + připomínky údržby
5. PZEM‑004T (energie) a tlakový snímač hladiny

Pozn.: testujeme fyzicky jen na ESP32‑S3; čidla, která nemáme na stole, by šla nejdřív jako „nevyzkoušeno na hardwaru“.

## Zdroje
- https://www.atomic14.com/esp32/sensors/ – srovnání čidel pro ESP32
- https://www.atomic14.com/esp32/sensors/scd41/ – SCD41
- https://github.com/TheRealFalseReality/AquaPi – akvárium (EC, DO, ORP, optická hladina)
- https://community.home-assistant.io/t/aquapi-open-source-aquarium-monitoring-automation-for-esphome-home-assistant/1019557
- https://www.elektormagazine.com/labs/esp32-weather-station-180468 – srážkoměr 0,33 mm, anemometr
- https://wgelard.github.io/personal-autonomous-weather-station/chapters/03-hardware.html – UV VEML6075, srážky
- https://esphome.io/components/sensor/pzem004t/ – PZEM‑004T
- https://deepbluembedded.com/home-assistant-energy-power-monitor-esp32-sct013-zmpt101b-esphome/ – SCT‑013
- https://www.atomic14.com/esp32/sensors/pms5003/ , https://www.atomic14.com/esp32/sensors/ens160/ , https://esphome.io/components/sensor/sen5x/ – kvalita vzduchu
- https://learn.adafruit.com/thermocouple.md?view=all – MAX31855 / MAX6675
- https://esp32.co.uk/max31865-esp32-esphome-pt100-pt1000-temperature-monitoring/ – MAX31865 PT100
