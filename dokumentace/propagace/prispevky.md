# Texty příspěvků o Plugo

Odkazy: web https://plugo.nomix.cz/ · GitHub https://github.com/Tonyla2013/plugo
Obrázky: `dokumentace/github/plocha.png`, `dokumentace/github/pridat.png`, `dokumentace/github/automatizace.png`, `dokumentace/github/mobil.png` (nejlépe zabere krátké video z mobilu: naklikám kartu → relé cvakne).

---

## Facebook — české skupiny (ESP32/Arduino, chytrá domácnost, akvaristika)

Ahoj, po 30 letech v údržbě CNC jsem si udělal vlastní systém pro ESP32, kde se **nic neprogramuje**.

**Plugo** („plug & go“) nahraješ do desky přímo z prohlížeče, přes USB. Pak si v mobilu nebo na PC naklikáš:
- čidla (teplota, vlhkost, světlo, pH, TDS, vzdálenost…), relé, světla s denní křivkou,
- automatizace typu „když je voda teplá → zapni chlazení“, s časovači (zpoždění, doběh, impulz),
- vlastní rozložení OLED displeje.

Ukázku si můžeš vyzkoušet hned v prohlížeči, bez desky: https://plugo.nomix.cz/
Kód je na GitHubu: https://github.com/Tonyla2013/plugo

Je zdarma pro vlastní použití. Budu rád za zpětnou vazbu — co vám chybí, co nefunguje.

#ESP32 #Arduino #ChytráDomácnost #Akvárium #DIY

---

## Facebook — akvaristické skupiny (kratší)

Hlídám akvárium deskou ESP32 za pár stovek: teplota vody, pH, TDS, světlo s východem a západem slunce, krmení na tlačítko s odpočtem na displeji. Všechno naklikané v prohlížeči, bez programování.

Vyzkoušej ukázku: https://plugo.nomix.cz/ (zdarma, kód na GitHubu: https://github.com/Tonyla2013/plugo)

---

## Reddit r/esp32 (anglicky)

**Title:** I made a no-code firmware + web editor for ESP32 — flash from the browser, build automations by clicking

**Text:**
I'm a maintenance technician (30 years on CNC machines), not a programmer by trade. I wanted my ESP32 boards to be configurable like a PLC, so I built **Plugo** ("plug & go"):

- flash it straight from Chrome/Edge over USB (esptool.js), no IDE
- add cards for sensors (DS18B20, SHT31, BH1750, VL53L0X, pH, TDS…), relays, PWM lights with a daily curve
- automations as blocks with timers (on-delay, off-delay, pulse, cycle) — running timers show a countdown on the card and on the OLED
- OLED layout designer, data logging, MQTT, ESP-NOW
- ESP32 / S2 / S3 / C3, English and Czech

Live demo in the browser (no board needed): https://plugo.nomix.cz/en/
Source: https://github.com/Tonyla2013/plugo

Feedback welcome — especially what sensors or features you'd want next.

---

## Reddit r/homeautomation, r/Aquariums

Stejný text jako r/esp32, v nadpisu zdůraznit téma:
- r/homeautomation: *No-code ESP32 controller: relays, sensors and timers set up from the browser*
- r/Aquariums: *I built a DIY aquarium controller on a $5 ESP32 — temp, pH, TDS, sunrise lights, all set up by clicking*

---

## Tipy

- Do každé skupiny vlož jiný úvod, ne stejný text všude najednou (vypadá to jako spam).
- Přidej obrázek nebo krátké video — příspěvky bez obrázku skoro nikdo nečte.
- Na dotazy odpovídej rychle, první hodina rozhoduje.
- Kdo najde chybu, ať ji napíše do Issues na GitHubu.
