# -*- coding: utf-8 -*-
"""Vygeneruje Word dokumentaci ESP OS."""
from pathlib import Path

from docx import Document
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

ROOT = Path(__file__).resolve().parent
IMG = ROOT / "obrazky"
OUT = ROOT / "ESP-OS-Dokumentace.docx"


def set_run_font(run, size=11, bold=False, color=None):
    run.font.name = "Calibri"
    run._element.rPr.rFonts.set(qn("w:eastAsia"), "Calibri")
    run.font.size = Pt(size)
    run.bold = bold
    if color:
        run.font.color.rgb = color


def add_h(doc, text, level=1):
    p = doc.add_heading(text, level=level)
    for run in p.runs:
        set_run_font(run, size=18 if level == 1 else 14 if level == 2 else 12, bold=True)
    return p


def add_p(doc, text, bold=False, size=11):
    p = doc.add_paragraph()
    run = p.add_run(text)
    set_run_font(run, size=size, bold=bold)
    p.paragraph_format.space_after = Pt(8)
    p.paragraph_format.line_spacing = 1.15
    return p


def add_bullets(doc, items):
    for item in items:
        p = doc.add_paragraph(style="List Bullet")
        run = p.add_run(item)
        set_run_font(run, size=11)
        p.paragraph_format.space_after = Pt(2)


def add_img(doc, name, caption, width_cm=16.5):
    path = IMG / name
    if not path.exists():
        add_p(doc, f"[Chybí obrázek: {name}]", bold=True)
        return
    doc.add_picture(str(path), width=Cm(width_cm))
    last = doc.paragraphs[-1]
    last.alignment = WD_ALIGN_PARAGRAPH.CENTER
    cap = doc.add_paragraph()
    cap.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = cap.add_run(caption)
    set_run_font(run, size=9, color=RGBColor(0x55, 0x55, 0x55))
    cap.paragraph_format.space_after = Pt(12)


def add_table(doc, headers, rows):
    table = doc.add_table(rows=1 + len(rows), cols=len(headers))
    table.style = "Table Grid"
    for i, h in enumerate(headers):
        cell = table.rows[0].cells[i]
        cell.text = h
        for p in cell.paragraphs:
            for run in p.runs:
                set_run_font(run, size=10, bold=True)
    for r_i, row in enumerate(rows):
        for c_i, val in enumerate(row):
            cell = table.rows[r_i + 1].cells[c_i]
            cell.text = str(val)
            for p in cell.paragraphs:
                for run in p.runs:
                    set_run_font(run, size=10)
    doc.add_paragraph()


def build():
    doc = Document()
    section = doc.sections[0]
    section.top_margin = Cm(2)
    section.bottom_margin = Cm(2)
    section.left_margin = Cm(2.2)
    section.right_margin = Cm(2.2)

    # Titul
    t = doc.add_paragraph()
    t.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = t.add_run("ESP OS")
    set_run_font(r, size=32, bold=True, color=RGBColor(0x1A, 0x23, 0x32))

    st = doc.add_paragraph()
    st.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = st.add_run("Dokumentace uživatele · verze 0.7.1")
    set_run_font(r, size=14, color=RGBColor(0x55, 0x66, 0x77))

    sub = doc.add_paragraph()
    sub.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = sub.add_run(
        "Vizuální automatizace pro ESP32-S3 bez programování\n"
        "Plocha · čidla · PWM světla · OLED · grafové automatizace"
    )
    set_run_font(r, size=11)

    add_p(doc, "Snímky v této příručce pocházejí z ukázkového návrhu (host náhled na localhost:8787/ui) "
          "s bohatou plochou: osvětlení, akvarijní čidla, spínače, OLED a tři automatizace od jednoduché po složitou.")

    add_img(doc, "01-plocha.png", "Obr. 1 — Plocha s kartami (ukázkový návrh)")

    # 1 Úvod
    add_h(doc, "1. Co je ESP OS", 1)
    add_p(doc, "ESP OS je malý „operační systém“ pro desku ESP32-S3. V prohlížeči skládáš karty "
          "(čidla, světla, spínače, displej) a automatizace taháním bloků a čar. Stejná plocha běží "
          "v náhledu na počítači i přímo na desce po nahrání firmwaru.")
    add_bullets(doc, [
        "České rozhraní, bez nutnosti psát kód.",
        "Živé úpravy — změny se ukládají a na desce běží dál i po zavření stránky.",
        "Host náhled: http://localhost:8787/ui/ · sestavení a OTA: http://localhost:8787/",
        "Na desce: Wi‑Fi AP (ESP-OS-xxxx · 192.168.4.1) nebo domácí síť (DHCP / pevná IP).",
    ])
    add_img(doc, "09-sestaveni.png", "Obr. 2 — Stránka sestavení a nahrání firmwaru")

    # 2 Rychlý start
    add_h(doc, "2. Rychlý start", 1)
    add_h(doc, "2.1 Náhled na PC", 2)
    add_bullets(doc, [
        "Ve složce host spusť: node server.js",
        "Otevři http://localhost:8787/ui/ a skládej návrh.",
        "Na http://localhost:8787/ sestav firmware (PlatformIO) a nahraj přes USB nebo OTA.",
    ])
    add_h(doc, "2.2 První spuštění desky", 2)
    add_bullets(doc, [
        "Připoj se k Wi‑Fi bodu desky, otevři 192.168.4.1 nebo /portal.",
        "Zadej domácí síť (Systém → Wi‑Fi). Volitelně zapni pevnou IP.",
        "Po připojení se čas stáhne přes NTP (střední Evropa). Do té doby časové křivky a plány čekají.",
    ])

    # 3 Plocha
    add_h(doc, "3. Plocha a ovládání", 1)
    add_p(doc, "Horní lišta: hodiny, stav sítě, Automatizace, Přidat, Návod, Systém. "
          "Karty na ploše ukazují živé hodnoty. Na telefonu/tabletu je mřížka (2× / 3× / 4×); "
          "na velkém displeji karty táhneš a měníš velikost úchytem v rohu.")
    add_bullets(doc, [
        "Připnout / Na ploše — karta na dashboardu.",
        "Nastavení — pin, podoba, křivka, členové skupiny / OLED…",
        "Klik do prázdné plochy zavře otevřené nabídky automatizace.",
    ])

    # 4 Přidání
    add_h(doc, "4. Přidání prvků", 1)
    add_p(doc, "Tlačítko Přidat otevře katalog předvoleb. Pak zvolíš GPIO a podobu karty. "
          "Vše jde později změnit v nastavení.")
    add_img(doc, "02-pridat.png", "Obr. 3 — Katalog předvoleb")

    add_h(doc, "4.1 Výstupy", 2)
    add_table(doc, ["Předvolba", "Druh", "Popis"], [
        ["Denní křivka / Světlo přes den", "pwm_curve", "PWM podle denní doby (body 0–24 h, 0–100 %)."],
        ["Ruční PWM", "pwm_curve", "Posuvník; automatika vypnutá, dokud ji nezapneš."],
        ["Výkon podle teploty", "pwm_map", "Mapuje vstup čidla na % výkonu (např. ventilátor)."],
        ["Skupina světel PWM", "pwm_group", "Jedna karta pro více kanálů (jméno, GPIO, %)."],
        ["Spínač", "digital_out", "Ruční zapnout / vypnout (jen 0/1)."],
    ])
    add_img(doc, "11-skupina-pwm.png", "Obr. 4 — Nastavení skupiny světel a simulace denní křivky")

    add_h(doc, "4.2 Časové spínače a termostat", 2)
    add_table(doc, ["Předvolba", "Druh", "Popis"], [
        ["Pracovní doba / Noční interval / Ráno a večer", "digital_schedule", "Intervaly ve dne; přes půlnoc OK."],
        ["Topení / Chlazení", "thermostat", "Cíl + hystereze, min/max, aktivní úroveň."],
    ])

    add_h(doc, "4.3 Čidla", 2)
    add_table(doc, ["Čidlo", "Rozhraní", "Jednotka / poznámka"], [
        ["Simulovaná teplota", "— (jen náhled)", "Vlna 2 minuty na PC."],
        ["DS18B20", "1-Wire", "°C"],
        ["DHT11 / DHT22", "digitální pin", "°C nebo % RH (dvě karty, stejný pin)."],
        ["SHT31", "I2C", "°C / % RH"],
        ["pH (PH-4502C)", "ADC", "pH 0–14, kalibrace V@4 a V@7."],
        ["TDS SEN0244", "ADC", "0–1000 ppm."],
        ["NTC z modulu pH", "ADC", "°C"],
        ["BH1750 / VEML7700", "I2C", "lux"],
        ["VL53L0X / L1X", "I2C", "cm (ToF)"],
        ["AS7341 PAR", "I2C", "µmol/m²/s (odhad)"],
    ])
    add_p(doc, "Meze a jednotky berou datasheet — v automatizaci neuvidíš „obecné %“ u TDS/pH/lux.")

    add_h(doc, "4.4 OLED displej", 2)
    add_p(doc, "OLED 128×64 (SSD1306, I2C 0x3C/0x3D) sdílí SDA/SCL s ostatními I2C. "
          "V nastavení zaškrtneš až 7 karet, které se mají vypisovat. Bez výběru zůstane "
          "starší chování: připnutá teplotní/čidlová čidla.")
    add_img(doc, "10-oled-nastaveni.png", "Obr. 5 — Výběr řádků na OLED")

    # 5 PWM sim
    add_h(doc, "5. Simulace denní křivky", 1)
    add_p(doc, "U denní křivky nebo skupiny světel spustíš simulaci 20 / 30 / 40 / 90 sekund. "
          "Za zvolený čas projede celý den (0–24 h) na vybraných kanálech. Ruční výkon se "
          "během simulace ignoruje. V náhledu funguje hned; na desce po nahrání firmwaru 0.7.1+.")

    # 6 Systém
    add_h(doc, "6. Systém", 1)
    add_img(doc, "04-system.png", "Obr. 6 — Systém: čas a Wi‑Fi včetně pevné IP")
    add_bullets(doc, [
        "Čas: NTP po Wi‑Fi, nebo ruční nastavení na desce.",
        "Wi‑Fi: SSID, heslo, volitelně pevná IP / brána / maska / DNS.",
        "Restart desky a obnovení návrhu z posledního nahrání (nebo ukázky v hostu).",
    ])

    # 7 Automatizace
    add_h(doc, "7. Automatizace (graf)", 1)
    add_p(doc, "Automatizace skládáš na tabuli: Vstup (co hlídáš) → Funkce (rozhodování) → Tak (co se stane). "
          "Čáru táhneš z pravé tečky na levou. U „Všechno najednou“ napoj víc vstupů. "
          "Oranžová větev = když platí, zelená = když neplatí.")
    add_img(doc, "05-automatizace-seznam.png", "Obr. 7 — Seznam automatizací")
    add_img(doc, "03-navod.png", "Obr. 8 — Vestavěný Návod s katalogem funkcí")

    add_h(doc, "7.1 Bloky", 2)
    add_table(doc, ["Blok", "Účel"], [
        ["Vstup", "Čidlo / termostat / jiné pravidlo + operátor (>, <, =, zapnuto…)."],
        ["Funkce", "Čas, logika, hystereze, paměť, pojistky…"],
        ["Tak", "Spínač zapni/vypni, nebo PWM na jas %."],
    ])

    add_h(doc, "7.2 Katalog funkcí", 2)
    add_h(doc, "Čas", 3)
    add_bullets(doc, [
        "Zpožděný start (TON) — počká, než výstup opravdu sepne.",
        "Doběh po vypnutí (TOF) — ještě chvíli běží po konci podmínky.",
        "Dávkovač / impulz (TP) — přesný počet sekund.",
        "Pravidelné opakování (cycle), Budík / týdenní plán (sched).",
        "Východ/západ slunce (astro), Plynulé rozednívání (ramp).",
    ])
    add_h(doc, "Senzor", 3)
    add_bullets(doc, [
        "Termostat / udržování hodnoty (hystereze).",
        "Hlídač bezpečného rozmezí (window).",
        "Kalibrace / vyhlazení / LUT — zatím spíš propouští; kalibraci nastav na kartě čidla.",
    ])
    add_h(doc, "Tlačítka a náběhy", 3)
    add_bullets(doc, [
        "Přepínač jedním tlačítkem (toggle), Start/Stop paměť (RS).",
        "Okamžik změny — stisk (RTRIG) / puštění (FTRIG).",
    ])
    add_h(doc, "Logika", 3)
    add_bullets(doc, [
        "Všechno najednou (AND), Stačí jedna (OR), Negace, XOR.",
        "Vzájemná pojistka (interlock), NAND, NOR.",
    ])
    add_h(doc, "Postup a údržba", 3)
    add_bullets(doc, [
        "Krokový scénář, Počítadlo, Timeout, Failsafe, HOA (servis), Motohodiny.",
    ])

    # 8 Tři příklady
    add_h(doc, "8. Tři ukázkové automatizace", 1)
    add_p(doc, "V ukázkovém návrhu jsou uložené tři automatizace — od jedné podmínky po větev s více čidly.")

    add_h(doc, "8.1 Jednoduchá — Přehřátí → Spínač", 2)
    add_p(doc, "Když DHT11 teplota stoupne nad 28 °C, zapni Spínač. Jinak Spínač vypni. "
          "Graf: jeden Vstup → brána → dvě větve Tak (zapni / vypni).")
    add_img(doc, "06-auto-jednoducha.png", "Obr. 9 — Jednoduchá automatizace")
    add_bullets(doc, [
        "Vstup: DHT11 teplota > 28",
        "Funkce: jednoduchá brána (OR s jedním vstupem)",
        "Tak ano: Spínač zapni · Tak ne: Spínač vypni",
    ])

    add_h(doc, "8.2 Střední — pH vysoko → CO₂ (Spínač2)", 2)
    add_p(doc, "CO₂ ventil (Spínač2) sepneme jen když je pH nad 7,2 a zároveň je dostatek světla "
          "(BH1750 > 50 lx). Navíc TON 10 s — krátké výkyvy pH ventil nespustí.")
    add_img(doc, "07-auto-stredni.png", "Obr. 10 — Střední automatizace (AND + TON)")
    add_bullets(doc, [
        "Vstupy: pH > 7,2 a Světlo BH1750 > 50",
        "Funkce: Všechno najednou (AND) → Zpožděný start 10 s",
        "Tak ano: Spínač2 zapni · když AND neplatí: Spínač2 vypni",
    ])

    add_h(doc, "8.3 Složitá — Akvárium hlídač", 2)
    add_p(doc, "Hlídá vodu: přehřátí nebo vysoké TDS spouští větev OR; nízké pH jde přes hysterezi. "
          "Obě větve se spojí AND. Pak interlock chrání konfliktní akce a TOF nechá doběhnout "
          "ventilátor. Výstupy: Čerpadlo a Spínač.")
    add_img(doc, "08-auto-slozita.png", "Obr. 11 — Složitá automatizace (OR + hystereze + AND + interlock + TOF)")
    add_bullets(doc, [
        "Vstupy: Teplota vody > 28 °C, TDS > 400 ppm, pH < 6,5",
        "Funkce: OR (teplota|TDS) + hystereze pH → AND → interlock + doběh TOF",
        "Tak: Čerpadlo zapni/vypni, Spínač zapni (doběh)",
    ])

    # 9 Pin mapa ukázky
    add_h(doc, "9. Ukázkový návrh — mapa prvků", 1)
    add_table(doc, ["Karta", "GPIO / poznámka"], [
        ["Osvětlení (skupina)", "Bílá 11, Modrá 12, Červená 13"],
        ["DHT11 teplota / vlhkost", "GPIO 4 (sdílený)"],
        ["pH / TDS", "GPIO 1 / GPIO 2 (ADC)"],
        ["BH1750 + OLED", "I2C SDA 8, SCL 9"],
        ["Teplota vody DS18B20", "GPIO 16"],
        ["Termostat topení", "GPIO 14, vstup Teplota vody"],
        ["Spínač / Spínač2 / Čerpadlo", "GPIO 5 / 6 / 7"],
        ["Noční interval / Pracovní doba", "GPIO 15 / 17"],
        ["Ventilátor dle teploty", "GPIO 18, vstup DHT11"],
    ])

    # 10 Tip
    add_h(doc, "10. Tipy a omezení", 1)
    add_bullets(doc, [
        "Max. cca 32 karet v jednom návrhu.",
        "I2C sběrnice je jedna — SDA/SCL musí sedět u všech I2C prvků.",
        "Simulovaná teplota na desce neběží — přidej opravdové čidlo.",
        "Kolize: více automatizací nesmí „rvát“ stejný Tak bez rozmyslu — UI na to upozorní.",
        "Po změně pevné IP se stránka otevře na nové adrese.",
        "Firmware 0.7.1: OLED members, pevná IP, PWM denní simulace.",
    ])

    add_h(doc, "11. Slovníček", 1)
    add_table(doc, ["Pojem", "Význam"], [
        ["Plocha", "Dashboard s kartami"],
        ["PWM", "Pulzně šířková modulace — jas světla 0–100 %"],
        ["Tak", "Akční blok automatizace"],
        ["TON / TOF", "Zpožděný start / doběh"],
        ["OTA", "Nahrání firmwaru po síti"],
        ["Host", "Náhled a sestavení na PC (port 8787)"],
    ])

    foot = doc.add_paragraph()
    foot.alignment = WD_ALIGN_PARAGRAPH.CENTER
    r = foot.add_run("\n— Konec dokumentace ESP OS 0.7.1 —\nSložka: dokumentace/ · snímky: dokumentace/obrazky/")
    set_run_font(r, size=9, color=RGBColor(0x77, 0x77, 0x77))

    doc.save(OUT)
    print("saved", OUT, OUT.stat().st_size)


if __name__ == "__main__":
    build()
