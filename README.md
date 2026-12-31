<div align="center">

# Plugo — plug & go

**Chytrá elektronika z ESP32 bez programování.**
Nahraj do desky z prohlížeče, připoj čidla a naklikej si, co má dělat.

[**▶ Vyzkoušet ukázku**](https://plugo.nomix.cz/) · [Nahrát do desky](https://plugo.nomix.cz/) · [English](https://plugo.nomix.cz/en/) · [Co je nového](ZMENY.md)

![Plugo — přehled akvária: teploty, pH, TDS, světlo s denní křivkou](dokumentace/github/plocha.png)

</div>

---

## Proč Plugo

Deska ESP32 stojí pár stovek a umí hlídat teplotu, spínat relé, řídit světla nebo poslat zprávu na mobil. Většinou ale znamená Arduino IDE, knihovny, kód a hodiny hledání, proč to nejede.

**Plugo to obrací:** firmware nahraješ jedním kliknutím z prohlížeče a všechno ostatní si poskládáš na stránce, kterou deska sama ukazuje. Žádná aplikace, žádný cloud, žádný účet.

> Vzniklo v dílně. Autor je technik, 30 let v údržbě CNC strojů, a chtěl, aby se ESP32 nastavovalo podobně snadno jako PLC: připojit, nastavit, jede.

## Za 5 minut od krabičky k fungující věci

1. **Vyzkoušej ukázku** na [plugo.nomix.cz](https://plugo.nomix.cz/). Běží celá v prohlížeči, deska není potřeba.
2. **Připoj desku přes USB** a v **Systém → Nahrát do desky** do ní Plugo nahraj (Chrome nebo Edge).
3. **Připoj ji k Wi‑Fi.** Deska vytvoří vlastní síť, přes mobil jí řekneš heslo k domácí Wi‑Fi.
4. **Klikni „Co chceš udělat?“** a vyber třeba *Hlídat teplotu v akváriu*. Plugo přidá karty, navrhne piny a ukáže, kam který drátek vede.

<p align="center">
  <img src="dokumentace/github/pridat.png" alt="Co chceš udělat? — recepty jako Hlídat teplotu v akváriu, Zalévat květinu, Rozsvítit při pohybu" width="49%">
  <img src="dokumentace/github/zapojeni.png" alt="Zapojení — co je na kterém pinu a který drátek kam" width="49%">
</p>

## Co umí

**Čidla a výstupy, přes 100 hotových předvoleb**
- teplota a vlhkost (DS18B20, DHT, SHT31/SHT4x, BME280, AHT…), CO₂, světlo, UV, prach, vzdálenost a hladina, váha, proud a výkon, pH, TDS, EC, ORP, půdní vlhkost, déšť, vítr
- pohyb, dveře, záplava, tlačítka, plovák, počítadla impulzů a elektroměry S0
- relé, spínače, PWM světla s denní křivkou (východ a západ slunce), LED pásky, servo, krokový a DC motor, dávkovací čerpadlo, bzučák
- displeje OLED, LCD, TM1637 a ST7735; rozšíření pinů přes PCF8574, ADS1115 a multiplexer
- sada **KY** (IR dálkové ovládání, joystick, mikrofon, tep a další)

**Automatizace, které přečteš jako větu**
- *„Když pH > 7,2 → zapni ventil CO₂“*, termostat s hysterezí, rozvrhy podle hodin, cyklovač, impulz, zpoždění a doběh
- pro pokročilé vlastní tabule s bloky a propojkami (A, NEBO, NE, XOR)
- automatizaci můžeš popsat vlastními slovy a nechat si ji poskládat s pomocí AI chatu
- běžící časovač vidíš s odpočtem na kartě i na displeji

![Automatizace — hotové šablony a seznam automatizací jako čitelné věty](dokumentace/github/automatizace.png)

**Všechno ostatní, co by sis jinak programoval sám**
- přehled s velkými čísly, časovou osou dne a grafy historie
- záznam hodnot do CSV, návrhář rozložení OLED displeje
- zprávy na mobil přes Telegram, ntfy nebo webhook
- MQTT (Home Assistant a spol.), ESP‑NOW mezi deskami bez routeru
- PIN pro ovládání, zálohy návrhu, Zpět a Znovu
- tabulka zapojení k vytištění
- simulace: hodnoty čidel si posuneš ručně a hned vidíš, co by automatizace udělala
- čeština a angličtina, funguje na mobilu i na PC

<p align="center">
  <img src="dokumentace/github/mobil.png" alt="Plugo na mobilu" width="300">
</p>

## Pro koho to je

- **Akvaristé a teraristé:** teplota, pH, CO₂, světlo se svítáním, krmení s odpočtem.
- **Chalupáři a zahrádkáři:** zalévání podle vlhkosti půdy, hlídání mrazu, zpráva při úniku vody.
- **Domácí kutilové:** větrák podle teploty, světlo na pohyb, garážová vrata, měření spotřeby.
- **Učitelé a kroužky:** děti vidí výsledek hned, bez hodin hledání chyb v kódu.
- **Každý, kdo má v šuplíku ESP32** a ještě nevymyslel, k čemu ho použít.

## Podporované desky

| deska | stav |
|---|---|
| **ESP32‑S3** | vyzkoušeno na hardwaru, doporučeno |
| ESP32, ESP32‑S2, ESP32‑C3 | sestaví se a jdou nahrát, na hardwaru zatím méně vyzkoušené |

Čidla, která autor zatím neměl v ruce, jsou v aplikaci označená **„neověřeno“**. Když je vyzkoušíš, dej vědět.

## Zapoj se

- 🐛 **Chyba nebo nápad?** Napiš do [Issues](https://github.com/Tonyla2013/plugo/issues). Hodí se i fotka zapojení.
- 🔌 **Chybí ti čidlo?** Napiš, které. Přidává se podle toho, o co je zájem.
- 🛠️ **Umíš programovat?** Pošli pull request — opravy i nová čidla jsou vítané.
- ⭐ **Líbí se ti Plugo?** Dej mu hvězdičku, ať ho najdou i další.

---

## Pro vývojáře

<details>
<summary>Struktura repozitáře, sestavení a testy</summary>

| složka | obsah |
|---|---|
| `firmware/` | firmware (PlatformIO, Arduino) a šablona webové stránky desky |
| `shared/` | společná logika stránky, překlady (`shared/i18n/`), testy |
| `scripts/` | sestavení stránky, webu a vydání firmwaru |
| `host/` | místní server pro náhled a nahrání |
| `Hosting/plugo/` | hotový web plugo.nomix.cz |
| `dokumentace/` | návod a obrázky |

```
cd firmware
pio run -e esp32s3                 # česky
PLUGO_LANG=en pio run -e esp32s3   # anglicky
```

Testy: `node shared/logic.test.mjs` (a další `shared/*.test.mjs`).

</details>

## In English

**Plugo turns an ESP32 into a no‑code controller.** Flash it straight from Chrome or Edge over USB, join your Wi‑Fi, then add sensors, relays, lights and automations by clicking. It uses the web page the board serves itself, with no app, cloud or account.

- 100+ ready-made presets for sensors, relays, PWM lights with a daily curve, displays, motors and more
- automations that read like sentences ("if pH > 7.2 → open the CO₂ valve"), plus a block editor for advanced logic
- history graphs, CSV logging, OLED layout designer, Telegram / ntfy / webhook alerts, MQTT, ESP‑NOW
- works on phone and desktop, in English and Czech

👉 **Live demo, no board needed:** https://plugo.nomix.cz/en/

## Licence

Plugo je **open source** pod licencí [GNU GPL v3](LICENSE). Smíš ho zdarma používat, upravovat a šířit dál, i komerčně — upravenou verzi ale musíš zveřejnit pod stejnou licencí, se zdrojovým kódem a s uvedením autora. Bez záruky.

*Open source under the [GNU GPL v3](LICENSE): use, modify and share it freely; modified versions must stay GPL with their source code and credit the author. No warranty.*

© 2026 Tonda Školas
