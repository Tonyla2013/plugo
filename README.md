# Plugo — plug & go

**Plugo** je firmware a webový editor pro desky ESP32. Desku nahraješ z prohlížeče, karty a automatizace si poskládáš klikáním — bez psaní kódu.

*Plugo is firmware and a web editor for ESP32 boards: flash it from the browser and build cards and automations by clicking, no coding. English version of the web: https://plugo.nomix.cz/en/*

👉 **Web, ukázka a nahrání do desky:** https://plugo.nomix.cz/

![Přidat prvek — vyber, co chceš udělat](dokumentace/github/pridat.png)

![Automatizace](dokumentace/github/automatizace.png)

Co je nového: [ZMENY.md](ZMENY.md) (poslední verze 3.3.7).

## Jak začít

1. Otevři https://plugo.nomix.cz/ a vyzkoušej ukázku přímo v prohlížeči.
2. Připoj desku ESP32 přes USB a v části **Systém → Nahrát do desky** do ní Plugo nahraj (Chrome nebo Edge).
3. Deska vytvoří Wi‑Fi síť, přes ni ji připojíš k domácí Wi‑Fi — dál už vše nastavuješ v prohlížeči.

Chyby a nápady piš do [Issues](https://github.com/Tonyla2013/plugo/issues). Když se ti Plugo líbí, dej mu ⭐.

## Co umí

- karty pro čidla (teplota, vlhkost, světlo, vzdálenost, pH, TDS, …), relé, PWM, časy a rozvrhy
- automatizace s podmínkami a časovači (zpoždění, doběh, impulz, cyklus) — běžící časovač je vidět na kartě i na displeji
- návrhář OLED displeje, záznam hodnot, grafy, MQTT, ESP‑NOW
- čeština i angličtina

## Podporované desky

ESP32, ESP32‑S2, ESP32‑S3, ESP32‑C3 (vyzkoušeno hlavně na ESP32‑S3).

## Struktura

| složka | obsah |
|---|---|
| `firmware/` | firmware (PlatformIO, Arduino) a šablona webové stránky desky |
| `shared/` | společná logika stránky, překlady (`shared/i18n/`), testy |
| `scripts/` | sestavení stránky, webu a release firmwaru |
| `host/` | místní server pro náhled a nahrání |
| `Hosting/plugo/` | hotový web plugo.nomix.cz |
| `dokumentace/` | návod a obrázky |

## Sestavení

```
cd firmware
pio run -e esp32s3                 # česky
PLUGO_LANG=en pio run -e esp32s3   # anglicky
```

Testy: `node shared/logic.test.mjs` (a další `shared/*.test.mjs`).

## Licence

Plugo je volně k použití pro vlastní potřebu, ale **není open source** — kopírování, úpravy a další šíření jen s písemným svolením autora. Podrobnosti v [LICENSE.txt](LICENSE.txt).

© 2026 Tonda Školas
