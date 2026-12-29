#include "sensors.h"

#include "display_drv.h"

#include <ArduinoJson.h>
#include <Adafruit_AS7341.h>
#include <Adafruit_VEML7700.h>
#include <DHT.h>
#include <SparkFun_VL53L1X.h>
#include <VL53L0X.h>
#include <Wire.h>
#include <math.h>

static int sdaPin = -1;
static int sclPin = -1;
static bool wireOk = false;

static bool wantDht = false;
static bool wantSht = false;
static bool wantPh = false;
static bool wantTds = false;
static bool wantNtc = false;
static bool wantBh = false;
static bool wantVeml = false;
static bool wantL0 = false;
static bool wantL1 = false;
static bool wantPar = false;
static bool wantOled = false;
static bool wantAht = false;
static bool wantHtu = false;
static bool wantRtc = false;
static bool rtcOk = false;
static bool ahtOk = false;
static bool htuOk = false;
static float ahtT = 0, ahtH = 0;
static float htuT = 0, htuH = 0;
static bool ahtValid = false;
static bool htuValid = false;

static float waterC = 25.0f;
static bool waterOk = false;

static DHT *dhtDev[4] = {nullptr, nullptr, nullptr, nullptr};
static int dhtPins[4];
static int dhtTypes[4];
static int dhtCount = 0;
static float dhtT[4];
static float dhtH[4];
static bool dhtValid[4];
static int dhtFails[4];

static bool shtOk = false;
static uint8_t shtAddr = 0;
static float shtT = 0;
static float shtH = 0;
static bool shtValid = false;
static int shtFails = 0;

static bool bhOk = false;
static uint8_t bhAddr = 0x23;
static bool vemlOk = false;
static Adafruit_VEML7700 veml;
static bool l0Ok = false;
static bool l1Ok = false;
static VL53L0X vl53l0x;
static SFEVL53L1X vl53l1x(Wire);
static bool parOk = false;
static Adafruit_AS7341 as7341;
static int parGain = 7;
static float parFilt = NAN;

static bool oledOk = false;
static uint8_t oledAddr = 0x3C;
static uint8_t fb[1024];

// Vyhlazení pH po pinech — dřív jedno společné: dvě pH čidla se střídavě nulovala a míchala.
struct PhEma { int pin; float ema; };
static PhEma phEmas[4] = {{-1, NAN}, {-1, NAN}, {-1, NAN}, {-1, NAN}};
static float *phEmaFor(int pin) {
  for (auto &e : phEmas) if (e.pin == pin) return &e.ema;
  for (auto &e : phEmas) if (e.pin < 0) { e.pin = pin; e.ema = NAN; return &e.ema; }
  phEmas[0] = {pin, NAN};
  return &phEmas[0].ema;
}
static float ntcC = 0;
static bool ntcValid = false;

static uint32_t lastPoll = 0;
static uint32_t lastInit = 0;
static bool announced = false;

struct Reading {
  float value;
  float extra;
  bool valid;
  bool hasExtra;
};

static Reading readings[32];

// BH1750 na ESP32-S3 se starým ovladačem I2C (jádro 2.x) při 100 kHz čtení nezvládne
// (zápis ano, čtení skončí chybou) — ověřeno na dvou modulech: při 50 kHz čte spolehlivě.
// Jádro 3.x má nový ovladač, který BH1750 přečte i při 100 kHz. Se BH1750 v návrhu jede
// celá sběrnice na ESP_OS_BH_HZ. Jde přepsat v platformio.ini: -DESP_OS_BH_HZ=50000.
// (Na 50 kHz s jádrem 3.x přestal odpovídat VL53L0X — proto ne nižší.)
#ifndef ESP_OS_BH_HZ
#if ESP_ARDUINO_VERSION_MAJOR >= 3
#define ESP_OS_BH_HZ 100000
#else
#define ESP_OS_BH_HZ 50000
#endif
#endif
static uint32_t busHz = 100000;

static void i2cRestore() {
  if (sdaPin < 0 || sclPin < 0) return;
  Wire.begin(sdaPin, sclPin, busHz);
  wireOk = true;
}

static bool i2cPresent(uint8_t addr) {
  if (!wireOk) return false;
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static void clearDht() {
  for (int i = 0; i < dhtCount; i++) delete dhtDev[i];
  dhtCount = 0;
}

static int dhtIndex(int pin) {
  for (int i = 0; i < dhtCount; i++) if (dhtPins[i] == pin) return i;
  return -1;
}

static void scanWants() {
  wantDht = wantSht = wantPh = wantTds = wantNtc = false;
  wantBh = wantVeml = wantL0 = wantL1 = wantPar = wantOled = false;
  wantAht = wantHtu = wantRtc = false;
  for (auto &b : gCfg.blocks) {
    // jen OLED SSD1306 — TM1637, ST7735 a LCD by jinak každých 10 s dostávaly init pro OLED na 0x3C
    if (b.kind == Kind::Display && (b.source == "ssd1306" || b.source.length() == 0)) wantOled = true;
    if (b.kind != Kind::Sensor) continue;
    if (b.source == "dht11" || b.source == "dht22") wantDht = true;
    else if (b.source == "sht31") wantSht = true;
    else if (b.source == "ph") wantPh = true;
    else if (b.source == "tds") wantTds = true;
    else if (b.source == "ntc") wantNtc = true;
    else if (b.source == "bh1750") wantBh = true;
    else if (b.source == "veml7700") wantVeml = true;
    else if (b.source == "vl53l0x") wantL0 = true;
    else if (b.source == "vl53l1x") wantL1 = true;
    else if (b.source == "as7341") wantPar = true;
    else if (b.source == "aht10") wantAht = true;
    else if (b.source == "htu21") wantHtu = true;
    else if (b.source == "ds3231") wantRtc = true;
  }
  busHz = wantBh ? ESP_OS_BH_HZ : 100000;
}

static void bindDht() {
  clearDht();
  if (!wantDht) return;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Sensor) continue;
    if (b.source != "dht11" && b.source != "dht22") continue;
    if (dhtIndex(b.pin) >= 0 || dhtCount >= 4) continue;
    int type = b.source == "dht11" ? DHT11 : DHT22;
    DHT *dev = new DHT(b.pin, type);
    dev->begin();
    dhtDev[dhtCount] = dev;
    dhtPins[dhtCount] = b.pin;
    dhtTypes[dhtCount] = type;
    dhtT[dhtCount] = 0;
    dhtH[dhtCount] = 0;
    dhtValid[dhtCount] = false;
    dhtFails[dhtCount] = 0;
    dhtCount++;
  }
}

// BH1750: po zapnutí napájení spí — nejdřív Power On (0x01), pak plynulé měření 1 lx (0x10).
static bool bhCmd(uint8_t addr, uint8_t cmd) {
  Wire.beginTransmission(addr);
  Wire.write(cmd);
  return Wire.endTransmission() == 0;
}

static uint32_t bhReadyAt = 0;  // první měření je hotové až po ~180 ms — dřív čtení selže
static uint8_t bhFails = 0;
static float bhLast = NAN;
static uint32_t bhLastRead = 0;  // luxmetr se čte každou sekundu, nezávisle na 2,5s odečtu

static bool bhStart(uint8_t addr) {
  // Jednorázové měření (0x20): čidlo změří, uloží výsledek a usne. Při každém čtení
  // se spustí další — odolné proti tomu, že čidlo za provozu „zapomene“ plynulý režim.
  bhCmd(addr, 0x01);                       // Power On (některé kusy ho neodkvitují — nevadí)
  delay(1);
  if (!bhCmd(addr, 0x20)) return false;    // One Time H-Resolution Mode (≈120 ms)
  // Datasheet: typ. 120 ms, max 180 ms — ale displej, který čeká na konec měření, se při 200 ms
  // trefoval do jeho konce (surově jen násobky 64, 576/640 místo 578). 300 ms má rezervu.
  bhReadyAt = millis() + 300;
  return true;
}

static uint8_t bhZeros = 0;

bool sensorsI2cQuiet() { return bhOk && (int32_t)(millis() - bhReadyAt) < 0; }

static void bindBh() {
  bhOk = false;
  bhZeros = 0;
  bhFails = 0;
  bhLast = NAN;
  if (!wireOk || !wantBh) return;
  if (busHz != ESP_OS_BH_HZ) {
    busHz = ESP_OS_BH_HZ;
    Wire.end();  // setClock za běhu se na S3 neprojeví — sběrnici znovu spustit
    i2cRestore();
  }
  const uint8_t addrs[] = {0x23, 0x5C};
  for (uint8_t addr : addrs) {
    if (bhStart(addr)) {
      bhOk = true;
      bhAddr = addr;
      Serial.printf("BH1750 0x%02X\n", addr);
      return;
    }
  }
}

static void bindSht() {
  shtOk = false;
  shtAddr = 0;
  shtValid = false;
  if (!wireOk || !wantSht) return;
  for (uint8_t addr = 0x44; addr <= 0x45; addr++) {
    if (!i2cPresent(addr)) continue;
    Wire.beginTransmission(addr);
    Wire.write(0x30);
    Wire.write(0xA2);
    if (Wire.endTransmission() != 0) continue;
    delay(2);
    shtOk = true;
    shtAddr = addr;
    shtFails = 0;
    Serial.printf("SHT31 0x%02X\n", addr);
    return;
  }
}

static void bindVeml() {
  vemlOk = false;
  if (!wireOk || !wantVeml) return;
  if (veml.begin()) {
    vemlOk = true;
    Serial.println("VEML7700");
  }
  i2cRestore();
}

static uint8_t tofModel() {
  if (!i2cPresent(0x29)) return 0;
  Wire.beginTransmission(0x29);
  Wire.write(0x01);
  Wire.write(0x0F);
  if (Wire.endTransmission(false) == 0 && Wire.requestFrom((uint8_t)0x29, (uint8_t)1) == 1) return Wire.read();
  return 0;
}

// VL53L0X: SOFT_RESET_GO2_SOFT_RESET_N (0xBF) — 0 = reset, 1 = rozběh; pak počkat na boot.
static void tofSoftReset() {
  Wire.beginTransmission(0x29);
  Wire.write(0xBF);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return;
  delay(2);
  Wire.beginTransmission(0x29);
  Wire.write(0xBF);
  Wire.write(0x01);
  Wire.endTransmission();
  delay(5);  // boot čidla ~1,2 ms
}

static void bindTof() {
  l0Ok = false;
  l1Ok = false;
  if (!wireOk || (!wantL0 && !wantL1)) return;
  uint8_t model = tofModel();
  if (model == 0xEA && wantL1) {
    vl53l1x.stopRanging();
    // begin() je bool, ale uvnitř vrací kód 0 = úspěch, takže true znamená chybu.
    if (!vl53l1x.begin()) {
      vl53l1x.setDistanceModeShort();
      vl53l1x.setTimingBudgetInMs(50);
      vl53l1x.startRanging();
      l1Ok = true;
      Serial.println("VL53L1X");
    }
    i2cRestore();
    return;
  }
  if (wantL0 && model != 0xEA) {
    vl53l0x.setTimeout(200);
    // Čidlo mohlo zůstat v nepřetržitém měření (restart ESP ho nevypne). Pozor: knihovní
    // stopContinuous() před init() zapíše 0 do registru 0x91 a init() si odtud čte
    // „stop variable“ — dálkoměr pak měří jen občas. Proto softwarový reset čidla,
    // který vrátí všechny registry na výchozí hodnoty.
    tofSoftReset();
    if (vl53l0x.init()) {
      vl53l0x.startContinuous(100);
      l0Ok = true;
      Serial.println("VL53L0X");
    }
  } else if (wantL1) {
    vl53l1x.stopRanging();
    if (!vl53l1x.begin()) {
      vl53l1x.setDistanceModeShort();
      vl53l1x.setTimingBudgetInMs(50);
      vl53l1x.startRanging();
      l1Ok = true;
      Serial.println("VL53L1X");
    }
  }
  i2cRestore();
}

static const as7341_gain_t kGains[] = {
    AS7341_GAIN_0_5X, AS7341_GAIN_1X, AS7341_GAIN_2X, AS7341_GAIN_4X, AS7341_GAIN_8X, AS7341_GAIN_16X,
    AS7341_GAIN_32X, AS7341_GAIN_64X, AS7341_GAIN_128X, AS7341_GAIN_256X, AS7341_GAIN_512X};

static void bindPar() {
  parOk = false;
  if (!wireOk || !wantPar) return;
  if (as7341.begin()) {
    as7341.setATIME(29);
    as7341.setASTEP(599);
    parGain = 7;
    as7341.setGain(kGains[parGain]);
    as7341.enableLED(false);
    parOk = true;
    parFilt = NAN;
    Serial.println("AS7341");
  }
  i2cRestore();
}

static void oledCmd(uint8_t cmd) {
  Wire.beginTransmission(oledAddr);
  Wire.write(0x00);
  Wire.write(cmd);
  Wire.endTransmission();
}

static void bindOled() {
  oledOk = false;
  if (!wireOk || !wantOled) return;
  uint8_t addr = i2cPresent(0x3C) ? 0x3C : (i2cPresent(0x3D) ? 0x3D : 0);
  if (!addr) return;
  oledAddr = addr;
  const uint8_t seq[] = {0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
                         0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1,
                         0xDB, 0x40, 0xA4, 0xA6, 0xAF};
  for (uint8_t cmd : seq) oledCmd(cmd);
  oledOk = true;
  Serial.printf("OLED 0x%02X\n", addr);
}

// v3 čidla (definice v sensors_v3.inc)
static void v3ScanWants();
static bool v3Missing();
static void v3TryInits();
static void v3Rebind();
static void kyRebind();

static void tryInits(bool force) {
  uint32_t now = millis();
  if (!force && lastInit != 0 && now - lastInit < 10000) return;
  bool missing = (wantBh && !bhOk) || (wantSht && !shtOk) || (wantVeml && !vemlOk) || (wantPar && !parOk) ||
                 (wantOled && !oledOk) || ((wantL0 || wantL1) && !l0Ok && !l1Ok) || v3Missing();
  if (!force && !missing) return;
  lastInit = now;
  if (wantBh && !bhOk) bindBh();
  if (wantSht && !shtOk) bindSht();
  if (wantVeml && !vemlOk) bindVeml();
  if ((wantL0 || wantL1) && !l0Ok && !l1Ok) bindTof();
  if (wantPar && !parOk) bindPar();
  if (wantOled && !oledOk) bindOled();
  v3TryInits();
  if (!announced && missing && ((wantBh && !bhOk) || (wantSht && !shtOk) || (wantVeml && !vemlOk) || (wantPar && !parOk) || (wantOled && !oledOk) || ((wantL0 || wantL1) && !l0Ok && !l1Ok))) {
    announced = true;
    Serial.println("Nektere I2C cidlo neodpovida");
  }
}

static bool resolveI2cFromBus(const Block &b, int &sda, int &scl);
void sensorsRebind() {
  scanWants();
  v3ScanWants();
  for (int i = 0; i < 32; i++) readings[i] = Reading{0, 0, false, false};
  for (auto &e : phEmas) e = {-1, NAN};
  ntcValid = false;
  announced = false;
  lastInit = 0;
  lastPoll = 0;
  sdaPin = -1;
  sclPin = -1;
  wireOk = false;
  bhOk = shtOk = vemlOk = l0Ok = l1Ok = parOk = oledOk = ahtOk = htuOk = rtcOk = false;
  v3Rebind();
  kyRebind();
  bindDht();
  for (auto &b : gCfg.blocks) {
    // první prvek, který opravdu má I2C piny (karta sběrnice, čidlo, displej I2C, PCF, ADS1115);
    // TM1637 a prvek bez pinů ho dřív „zabraly“ a všechna I2C zařízení zůstala mrtvá
    bool i2c = b.kind == Kind::I2cBus || b.kind == Kind::Ads1115 || b.kind == Kind::I2cExpander ||
               (b.kind == Kind::Sensor && sensorIsI2c(b.source)) || (b.kind == Kind::Display && (b.source == "ssd1306" || b.source == "lcd1602" || b.source == "lcd2004" || b.source.length() == 0));
    if (!i2c) continue;
    int sda, scl;
    if (b.kind == Kind::I2cBus) { sda = b.pin; scl = b.pin2; }
    else if (!resolveI2cFromBus(b, sda, scl)) continue;
    if (sda < 0 || scl < 0) continue;
    sdaPin = sda;
    sclPin = scl;
    break;
  }
  if (sdaPin >= 0 && sclPin >= 0) i2cRestore();
  tryInits(true);
}

void sensorsSetWater(float celsius, bool valid) {
  waterOk = valid;
  if (valid) waterC = celsius;
}

static float readVolts(int pin) {
  analogSetPinAttenuation(pin, ADC_11db);
  uint32_t sum = 0;
  const int n = 8;
  for (int i = 0; i < n; i++) {
    sum += analogReadMilliVolts(pin);
    delayMicroseconds(200);
  }
  return (sum / (float)n) / 1000.0f;
}

static float phFromVoltage(float volts, float v4, float v7) {
  if (volts < 0.0f) return -1.0f;
  float dv = v7 - v4;
  float slope = fabsf(dv) < 0.15f ? -5.5f : 3.0f / dv;
  float ph = 7.0f + slope * (volts - v7);
  if (ph < 0.0f) ph = 0.0f;
  if (ph > 14.0f) ph = 14.0f;
  return ph;
}

// vccSide: NTC je mezi 3V3 a signálem, 10k k GND (KY-013, KY-028 AO) — jinak NTC k GND, 10k k 3V3
static float ntc10k(float volts, bool vccSide = false) {
  auto at = [&](float vcc) -> float {
    if (volts < 0.05f || volts > vcc - 0.05f) return NAN;
    float r = vccSide ? 10000.0f * (vcc - volts) / volts : 10000.0f * volts / (vcc - volts);
    if (r < 100.0f || r > 500000.0f) return NAN;
    float tK = 1.0f / (1.0f / 298.15f + logf(r / 10000.0f) / 3950.0f);
    return tK - 273.15f;
  };
  // dělič z 3,3 V (vstup ESP32 víc nesnese). Dřív se nejdřív zkoušelo 5 V — to nikdy nevrátilo NAN,
  // takže výpočet pro 3,3 V se nepoužil a teplota ujížděla o +16 až +25 °C.
  float t = at(3.3f);
  if (isnan(t) || t < -20.0f || t > 80.0f) return NAN;
  return t;
}

static uint8_t crc8(const uint8_t *data, int len) {
  uint8_t crc = 0xFF;
  for (int i = 0; i < len; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
  }
  return crc;
}

static bool readSht(float &tc, float &rh) {
  if (!shtOk) return false;
  Wire.beginTransmission(shtAddr);
  Wire.write(0x24);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  delay(20);
  if (Wire.requestFrom((int)shtAddr, 6) != 6) return false;
  uint8_t b[6];
  for (int i = 0; i < 6; i++) b[i] = Wire.read();
  if (crc8(b, 2) != b[2] || crc8(b + 3, 2) != b[5]) return false;
  uint16_t rawT = ((uint16_t)b[0] << 8) | b[1];
  uint16_t rawH = ((uint16_t)b[3] << 8) | b[4];
  tc = -45.0f + 175.0f * (rawT / 65535.0f);
  rh = 100.0f * (rawH / 65535.0f);
  if (rh < 0.0f) rh = 0.0f;
  if (rh > 100.0f) rh = 100.0f;
  return tc > -40.0f && tc < 125.0f;
}

// Jedno čtení výsledku (2 bajty). −1 = čidlo neodpovědělo.
static int bhReadRaw() {
  if (Wire.requestFrom(bhAddr, (uint8_t)2) != 2) {
    while (Wire.available()) Wire.read();
    return -1;
  }
  int hi = Wire.read();
  return (hi << 8) | Wire.read();
}

static uint32_t bhGlitches = 0;
// Provoz na sběrnici během měření BH1750 — hlavně překreslení OLED (~1 kB) — snižoval jeho
// výsledek až na třetinu (ověřeno na ESP32-S3 s VL53L0X a SSD1306). Proto je sběrnice po
// dobu měření (~180 ms) tichá: displej i odečet ostatních čidel počkají (sensorsI2cQuiet).

static float readBh() {
  if (!bhOk) return NAN;
  if ((int32_t)(millis() - bhReadyAt) < 0) return bhLast;  // ještě měří
  // BH1750 nemá kontrolní součet: rušení na sběrnici (dlouhé dráty, ruka u modulu jiného
  // čidla) změní bity a nesmysl by prošel. Po změření drží výsledek, dokud nezačne nové
  // měření — přečti ho proto dvakrát a ber jen shodu (případně třetí čtení jako rozhodčí).
  int raw = bhReadRaw();
  int again = raw >= 0 ? bhReadRaw() : -1;
  if (raw >= 0 && again >= 0 && again != raw) {
    int third = bhReadRaw();
    bhGlitches++;
    if (bhGlitches <= 5 || bhGlitches % 50 == 0) Serial.printf("BH1750: cteni nesouhlasi (%d/%d/%d), celkem %lu\n", raw, again, third, (unsigned long)bhGlitches);
    if (third == raw || third == again) again = raw = third;
    else return bhLast;  // nic se neshoduje — příště se čte znovu tentýž výsledek
  }
  if (raw < 0 || again < 0) {
    if (++bhFails >= 3) bhOk = false;  // až po třech chybách za sebou → znovu najít
    return bhLast;
  }
  bhFails = 0;
  bhStart(bhAddr);  // Power On + start probudí i čidlo, které hlásí stále 0
  bhLast = raw / 1.2f;
  return bhLast;
}

static void bhFill(const Block &b, Reading &r) {
  if (isnan(bhLast) || bhLast < 0 || !bhOk) return;
  r.value = bhLast * b.scale;
  if (r.value > 65535) r.value = 65535;  // BH1750FVI datasheet
  r.valid = true;
}

// Luxmetr každou sekundu: přečíst hotové měření, hned spustit další a obnovit karty světla.
static void bhFast(uint32_t now) {
  if (!wantBh || !bhOk) return;
  if ((int32_t)(now - bhReadyAt) < 0 || now - bhLastRead < 1000) return;
  bhLastRead = now;
  readBh();
  for (int i = 0; i < (int)gCfg.blocks.size() && i < 32; i++) {
    const Block &b = gCfg.blocks[i];
    if (b.kind != Kind::Sensor || b.source != "bh1750") continue;
    readings[i] = Reading{0, 0, false, false};
    bhFill(b, readings[i]);
  }
}

static float ambient() {
  if (waterOk) return waterC;
  for (int i = 0; i < dhtCount; i++) if (dhtValid[i]) return dhtT[i];
  if (shtValid) return shtT;
  if (ntcValid) return ntcC;
  return 25.0f;
}

static void readDhtAll() {
  for (int i = 0; i < dhtCount; i++) {
    float t = dhtDev[i]->readTemperature();
    float h = dhtDev[i]->readHumidity();
    if (isnan(t) || isnan(h)) {
      dhtFails[i]++;
      if (dhtFails[i] >= 3) dhtValid[i] = false;
      continue;
    }
    dhtFails[i] = 0;
    dhtT[i] = t;
    dhtH[i] = h;
    dhtValid[i] = true;
  }
}

// Po výpadku napájení (servo, relé) se VL53L0X umí „zaseknout“: na sběrnici je, ale měření
// nikdy nedoběhne (timeout). Pět timeoutů po sobě → čidlo znovu nastavit. Mimo dosah (8190)
// není chyba — to jen ukáže „– –“.
static uint8_t l0Timeouts = 0;
static uint32_t l0RetryAt = 0;

static float readDistance(bool l1) {
  int mm = -1;
  if (!l1 && !l0Ok && wantL0 && (int32_t)(millis() - l0RetryAt) >= 0) {
    l0RetryAt = millis() + 10000;
    bindTof();
  }
  if (!l1 && l0Ok) {
    uint16_t raw = vl53l0x.readRangeContinuousMillimeters();
    if (!vl53l0x.timeoutOccurred()) { mm = (int)raw; l0Timeouts = 0; }
    else if (++l0Timeouts >= 5) {
      l0Timeouts = 0;
      l0RetryAt = millis() + 10000;
      Serial.println("VL53L0X: timeout, znovu nastavuji");
      bindTof();
    }
  } else if (l1 && l1Ok) {
    if (vl53l1x.checkForDataReady()) {
      mm = vl53l1x.getDistance();
      vl53l1x.clearInterrupt();
    }
  }
  // VL53L0X ~2–200 cm, VL53L1X delší dosah ~2–400 cm.
  const int maxMm = l1 ? 4000 : 2000;
  if (mm < 20 || mm > maxMm) return NAN;
  return mm / 10.0f;
}

// Dálkoměr: naměřené cm (s korekcí) → hodnota karty podle kalibrace (shodně s distanceValue
// v shared/logic.mjs). Surová vzdálenost jde vždy do extra — editor z ní nastaví body kalibrace.
static void distanceFill(const Block &b, float cm, Reading &r) {
  if (isnan(cm)) return;
  r.extra = cm;
  r.hasExtra = true;
  if (b.mode == "level") {
    float h = b.inMin - cm;
    r.value = h < 0 ? 0 : h;
  } else if (b.mode == "pct") {
    float span = b.inMin - b.inMax;
    if (fabsf(span) < 0.5f) return;  // body splývají — hodnota neplatná
    float p = (b.inMin - cm) / span * 100.0f;
    r.value = p < 0 ? 0 : p > 100 ? 100 : p;
  } else {
    r.value = cm;
  }
  r.valid = true;
}

static float readPar(float scale) {
  if (!parOk || !i2cPresent(0x39) || !as7341.readAllChannels()) {
    parOk = false;
    return NAN;
  }
  static const as7341_color_channel_t ids[] = {
      AS7341_CHANNEL_415nm_F1, AS7341_CHANNEL_445nm_F2, AS7341_CHANNEL_480nm_F3, AS7341_CHANNEL_515nm_F4,
      AS7341_CHANNEL_555nm_F5, AS7341_CHANNEL_590nm_F6, AS7341_CHANNEL_630nm_F7, AS7341_CHANNEL_680nm_F8};
  static const float wave[] = {415, 445, 480, 515, 555, 590, 630, 680};
  uint16_t peak = 0;
  float photons = 0;
  for (int i = 0; i < 8; i++) {
    uint16_t raw = as7341.getChannel(ids[i]);
    if (raw > peak) peak = raw;
    float basic = as7341.toBasicCounts(raw);
    if (basic < 0) basic = 0;
    photons += basic * (wave[i] / 555.0f);
  }
  float ppfd = photons * 12.0f * scale;
  if (ppfd < 0) ppfd = 0;
  if (ppfd > 4000) ppfd = 4000;
  parFilt = isnan(parFilt) ? ppfd : 0.35f * ppfd + 0.65f * parFilt;
  bool saturated = peak >= 64000;
  if (saturated && parGain > 0) as7341.setGain(kGains[--parGain]);
  else if (peak < 3500 && parGain < 9) as7341.setGain(kGains[++parGain]);
  return parFilt;
}

static int blockIndex(const Block &block) {
  for (int i = 0; i < (int)gCfg.blocks.size() && i < 32; i++) if (&gCfg.blocks[i] == &block) return i;
  for (int i = 0; i < (int)gCfg.blocks.size() && i < 32; i++) if (gCfg.blocks[i].id == block.id) return i;
  return -1;
}

static bool readAht();
static bool readHtu();

#include "sensors_v3.inc"
#include "sensors_ky.inc"
#include "ble_sensors.h"
#include "espnow_link.h"

void sensorsPoll(uint32_t now) {
  // knoflík reaguje hned, ne až po 2,5 s
  for (int i = 0; i < (int)gCfg.blocks.size() && i < 32; i++) {
    Block &b = gCfg.blocks[i];
    if (b.kind != Kind::Sensor || b.source != "encoder") continue;
    EncMem *e = encOf(b.pin);
    if (!e) continue;
    encUpdate(b, *e, now);
    encFill(b, *e, readings[i]);
  }
  bhFast(now);
  // KY: tep se vzorkuje pořád, IR a joystick reagují hned (ne až po 2,5 s)
  kyFast(now);
  static uint32_t kyAt = 0;
  if (now - kyAt >= 50) {
    kyAt = now;
    for (int i = 0; i < (int)gCfg.blocks.size() && i < 32; i++) {
      Block &b = gCfg.blocks[i];
      if (b.kind != Kind::Sensor || (b.source != "ir" && b.source != "joystick" && b.source != "pulse")) continue;
      Reading r = Reading{0, 0, false, false};
      kyRead(b, r);
      readings[i] = r;
    }
  }
  if (sensorsI2cQuiet()) return;  // BH1750 měří — ostatní čidla počkají, sběrnice je tichá
  if (lastPoll != 0 && now - lastPoll < 2500) return;
  lastPoll = now;
  tryInits(false);
  if (wantDht) readDhtAll();
  if (wantSht) {
    float t = 0, h = 0;
    if (readSht(t, h)) {
      shtT = t;
      shtH = h;
      shtValid = true;
      shtFails = 0;
    } else if (++shtFails >= 3) {
      shtValid = false;
      shtOk = false;
    }
  }
  v3PollShared();
  ntcValid = false;
  for (int i = 0; i < (int)gCfg.blocks.size() && i < 32; i++) {
    Block &b = gCfg.blocks[i];
    Reading &r = readings[i];
    r = Reading{0, 0, false, false};
    if (b.kind != Kind::Sensor) continue;
    if (v3Read(b, i, r)) continue;
    if (kyRead(b, r)) continue;
    if (b.source == "espnow") {
      RemoteReading rr;
      // druhá deska posílá každých 5 s; po minutě ticha hodnotu zahodíme
      if (b.remote.length() && espnowGet(b.remote, rr) && rr.valid && rr.ageS < 60) {
        r.value = rr.value + (b.metric == "temp" ? b.offset : 0);
        r.valid = true;
      }
      continue;
    }
    if (b.source == "ble") {
      BleReading br;
      // vysílají každých pár sekund až minut; po 15 minutách ticha hodnotu zahodíme
      if (b.bleAddr.length() && bleSensorsGet(b.bleAddr, br) && br.ageS < 900) {
        if (b.metric == "hum" && br.hasHum) { r.value = br.hum + b.offset; r.valid = true; }
        else if (b.metric == "batt" && br.hasBatt) { r.value = br.batt; r.valid = true; }
        else if (b.metric != "hum" && b.metric != "batt" && br.hasTemp) { r.value = br.temp + b.offset; r.valid = true; }
        if (r.valid && b.metric == "hum") r.value = r.value < 0 ? 0 : r.value > 100 ? 100 : r.value;
      }
      continue;
    }
    if (b.source == "dht11" || b.source == "dht22") {
      int ix = dhtIndex(b.pin);
      if (ix >= 0 && dhtValid[ix]) {
        r.value = (b.metric == "hum" ? dhtH[ix] : dhtT[ix]) + b.offset;
        if (b.metric == "hum") {
          if (r.value < 0) r.value = 0;
          if (r.value > 100) r.value = 100;
        }
        r.valid = true;
      }
    } else if (b.source == "sht31" && shtValid) {
      r.value = (b.metric == "hum" ? shtH : shtT) + b.offset;
      if (b.metric == "hum") {
        if (r.value < 0) r.value = 0;
        if (r.value > 100) r.value = 100;
      }
      r.valid = true;
    } else if (b.source == "ntc") {
      float t = ntc10k(readVolts(b.pin), b.mode == "vcc");
      if (!isnan(t)) {
        ntcC = t;
        ntcValid = true;
        r.value = t + b.offset;
        r.valid = true;
      }
    } else if (b.source == "ph") {
      float volts = readVolts(b.pin);
      float &phEma = *phEmaFor(b.pin);
      phEma = isnan(phEma) ? volts : 0.2f * volts + 0.8f * phEma;
      r.value = phFromVoltage(phEma, b.v4, b.v7);
      r.valid = r.value >= 0.0f;
      if (r.valid && b.kh > 0.1f) {
        float co2 = 3.0f * b.kh * powf(10.0f, 7.0f - r.value);
        if (co2 < 0) co2 = 0;
        if (co2 > 200) co2 = 200;
        r.extra = co2;
        r.hasExtra = true;
      }
    } else if (b.source == "tds") {
      float volts = readVolts(b.pin);
      float temp = ambient();
      float coef = 1.0f + 0.02f * (temp - 25.0f);
      if (coef < 0.1f) coef = 0.1f;
      float v = volts / coef;
      // Gravity SEN0244 polynomial + TDS = EC/2; datasheet range 0–1000 ppm.
      float tds = (133.42f * v * v * v - 255.86f * v * v + 857.39f * v) * 0.5f * b.scale;
      if (tds < 0) tds = 0;
      if (tds > 1000) tds = 1000;
      r.value = tds;
      r.valid = true;
    } else if (b.source == "bh1750") {
      bhFill(b, r);  // čte se zvlášť každou sekundu (bhFast)
    } else if (b.source == "veml7700" && vemlOk) {
      float lux = veml.readLux();
      if (!isnan(lux) && lux >= 0) {
        r.value = lux * b.scale;
        if (r.value > 140000) r.value = 140000; // VEML7700 datasheet
        r.valid = true;
      } else vemlOk = false;
    } else if (b.source == "vl53l0x" || b.source == "vl53l1x") {
      float cm = readDistance(b.source == "vl53l1x");
      if (!isnan(cm)) {
        if (b.source == "vl53l0x" && cm > 200) cm = 200;
        if (b.source == "vl53l1x" && cm > 400) cm = 400;
        distanceFill(b, cm + b.offset, r);
      }
    } else if (b.source == "as7341") {
      float par = readPar(b.scale);
      if (!isnan(par)) {
        r.value = par;
        r.valid = true;
      }
    } else if (b.source == "aht10") {
      if (readAht()) {
        ahtValid = true;
        r.value = (b.metric == "hum" ? ahtH : ahtT) + b.offset;
        if (b.metric == "hum") {
          if (r.value < 0) r.value = 0;
          if (r.value > 100) r.value = 100;
        }
        r.valid = true;
      } else ahtValid = false;
    } else if (b.source == "htu21") {
      if (readHtu()) {
        htuValid = true;
        r.value = (b.metric == "hum" ? htuH : htuT) + b.offset;
        if (b.metric == "hum") {
          if (r.value < 0) r.value = 0;
          if (r.value > 100) r.value = 100;
        }
        r.valid = true;
      } else htuValid = false;
    }
  }
}

bool sensorsRead(const Block &block, float &value, bool &valid, float &extra, bool &hasExtra) {
  int ix = blockIndex(block);
  if (ix < 0) {
    valid = false;
    hasExtra = false;
    return false;
  }
  value = readings[ix].value;
  valid = readings[ix].valid;
  extra = readings[ix].extra;
  hasExtra = readings[ix].hasExtra;
  return true;
}

const char *sensorUnit(const Block &block) {
  if (block.kind == Kind::Sensor) {
    const char *u = v3Unit(block);
    if (u) return u;
  }
  if (block.source == "espnow") return block.metric == "temp" ? "C" : block.metric == "hum" ? "%" : "";
  if (block.metric == "hum" || block.metric == "batt") return "%";
  if (block.source == "ph") return "pH";
  if (block.source == "tds") return "ppm";
  if (block.source == "bh1750" || block.source == "veml7700") return "lx";
  if (block.source == "vl53l0x" || block.source == "vl53l1x") return block.mode == "pct" ? "%" : "cm";
  if (block.source == "as7341") return "umol";
  if (block.kind == Kind::Display) return "";
  return "C";
}

static const uint8_t kGlyphs[][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00},
    {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31}, {0x18, 0x14, 0x12, 0x7F, 0x10},
    {0x27, 0x45, 0x45, 0x45, 0x39}, {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03},
    {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E}, {0x7E, 0x11, 0x11, 0x11, 0x7E},
    {0x7F, 0x49, 0x49, 0x49, 0x36}, {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x41, 0x41, 0x22, 0x1C},
    {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 0x09, 0x09, 0x09, 0x01}, {0x3E, 0x41, 0x49, 0x49, 0x7A},
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, {0x00, 0x41, 0x7F, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3F, 0x01},
    {0x7F, 0x08, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40}, {0x7F, 0x02, 0x0C, 0x02, 0x7F},
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, {0x3E, 0x41, 0x41, 0x41, 0x3E}, {0x7F, 0x09, 0x09, 0x09, 0x06},
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31},
    {0x01, 0x01, 0x7F, 0x01, 0x01}, {0x3F, 0x40, 0x40, 0x40, 0x3F}, {0x1F, 0x20, 0x40, 0x20, 0x1F},
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, {0x63, 0x14, 0x08, 0x14, 0x63}, {0x07, 0x08, 0x70, 0x08, 0x07},
    {0x61, 0x51, 0x49, 0x45, 0x43}, {0x00, 0x60, 0x60, 0x00, 0x00}, {0x00, 0x36, 0x36, 0x00, 0x00},
    {0x08, 0x08, 0x08, 0x08, 0x08}, {0x20, 0x10, 0x08, 0x04, 0x02}, {0x23, 0x13, 0x08, 0x64, 0x62}};

static int glyphIndex(char c) {
  const char *map = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.:-/%";
  for (int i = 0; map[i]; i++) if (map[i] == c) return i;
  return -1;
}

static char foldChar(uint8_t a, uint8_t b) {
  if (a == 0xC3) {
    if (b == 0xA1 || b == 0x81) return 'A';
    if (b == 0xA9 || b == 0x89) return 'E';
    if (b == 0xAD || b == 0x8D) return 'I';
    if (b == 0xB3 || b == 0x93) return 'O';
    if (b == 0xBA || b == 0x9A || b == 0xBC || b == 0x9C) return 'U';
    if (b == 0xBD || b == 0x9D) return 'Y';
  }
  if (a == 0xC4) {
    if (b == 0x8D || b == 0x8C) return 'C';
    if (b == 0x8F || b == 0x8E) return 'D';
    if (b == 0x9B || b == 0x9A) return 'E';
    if (b == 0x9E || b == 0x9D) return 'N';
  }
  if (a == 0xC5) {
    if (b == 0x99 || b == 0x98) return 'R';
    if (b == 0xA1 || b == 0xA0) return 'S';
    if (b == 0xA5 || b == 0xA4) return 'T';
    if (b == 0xAF || b == 0xAE) return 'U';
    if (b == 0xBE || b == 0xBD) return 'Z';
  }
  return 0;
}

static void drawChar(int x, int page, char c) {
  int ix = glyphIndex(c);
  if (ix < 0 || page < 0 || page > 7) return;
  for (int col = 0; col < 5; col++) {
    int xx = x + col;
    if (xx < 0 || xx >= 128) continue;
    fb[page * 128 + xx] = kGlyphs[ix][col];
  }
}

static void paintLine(int page, const String &line) {
  char text[22];
  int n = 0;
  for (unsigned i = 0; i < line.length() && n < 21;) {
    uint8_t c = (uint8_t)line[i];
    if (c < 128) {
      if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
      text[n++] = glyphIndex((char)c) >= 0 ? (char)c : ' ';
      i++;
    } else if (i + 1 < line.length()) {
      char folded = foldChar(c, (uint8_t)line[i + 1]);
      if (folded) text[n++] = folded;
      i += 2;
    } else i++;
  }
  text[n] = 0;
  for (int i = 0; text[i] && i < 21; i++) drawChar(i * 6, page, text[i]);
}

// ---- OLED návrhář: prvky s pozicí v pixelech a velikostí 1–4 ----
static int foldText(const String &line, char *out, int maxLen) {
  int n = 0;
  for (unsigned i = 0; i < line.length() && n < maxLen;) {
    uint8_t c = (uint8_t)line[i];
    if (c < 128) {
      if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
      if (c == ',') c = '.';
      out[n++] = glyphIndex((char)c) >= 0 ? (char)c : ' ';
      i++;
    } else if (i + 1 < line.length()) {
      if (c == 0xC2 && (uint8_t)line[i + 1] == 0xB0) { i += 2; continue; }  // znak ° vynechat
      char folded = foldChar(c, (uint8_t)line[i + 1]);
      if (folded) out[n++] = folded;
      i += 2;
    } else i++;
  }
  out[n] = 0;
  return n;
}

static inline void oledPx(int x, int y) {
  if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
  fb[(y >> 3) * 128 + x] |= (uint8_t)(1 << (y & 7));
}

void sensorsOledClear() { memset(fb, 0, sizeof(fb)); }

void sensorsOledText(int x, int y, int size, const String &text) {
  if (size < 1) size = 1;
  if (size > 4) size = 4;
  char buf[48];
  int n = foldText(text, buf, 47);
  for (int i = 0; i < n; i++) {
    int ix = glyphIndex(buf[i]);
    if (ix < 0) continue;
    int cx = x + i * 6 * size;
    if (cx >= 128) break;
    for (int col = 0; col < 5; col++) {
      uint8_t bits = kGlyphs[ix][col];
      for (int row = 0; row < 8; row++) {
        if (!(bits & (1 << row))) continue;
        for (int dx = 0; dx < size; dx++)
          for (int dy = 0; dy < size; dy++) oledPx(cx + col * size + dx, y + row * size + dy);
      }
    }
  }
}

void sensorsOledFlush(const Block &disp) {
  if (!oledOk || disp.source != "ssd1306") return;
  for (int page = 0; page < 8; page++) {
    oledCmd(0xB0 + page);
    oledCmd(0x00);
    oledCmd(0x10);
    for (int col = 0; col < 128; col += 16) {
      Wire.beginTransmission(oledAddr);
      Wire.write(0x40);
      for (int i = 0; i < 16; i++) Wire.write(fb[page * 128 + col + i]);
      if (Wire.endTransmission() != 0) {
        oledOk = false;
        return;
      }
    }
  }
}

static uint8_t bcd(uint8_t v) { return (uint8_t)(((v >> 4) * 10) + (v & 0x0F)); }

static bool readDs3231(int &sod) {
  if (!wireOk || !i2cPresent(0x68)) return false;
  Wire.beginTransmission(0x68);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)0x68, (uint8_t)3) != 3) return false;
  uint8_t sec = bcd(Wire.read() & 0x7F);
  uint8_t min = bcd(Wire.read());
  uint8_t hreg = Wire.read();
  uint8_t hr;
  if (hreg & 0x40) {  // 12h režim: bit 5 = odpoledne, hodiny 1–12
    hr = bcd(hreg & 0x1F) % 12;
    if (hreg & 0x20) hr += 12;
  } else {
    hr = bcd(hreg & 0x3F);
  }
  if (sec > 59 || min > 59 || hr > 23) return false;
  sod = hr * 3600 + min * 60 + sec;
  rtcOk = true;
  return true;
}

static uint8_t toBcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

/** Seřídí DS3231 podle času z internetu (24h režim). Volá se nejvýš 1× za hodinu. */
void sensorsRtcSync(int sod) {
  if (!wantRtc || !wireOk || sod < 0 || sensorsI2cQuiet() || !i2cPresent(0x68)) return;
  int cur;
  if (readDs3231(cur)) {
    int d = abs(cur - sod);
    if (d > 43200) d = 86400 - d;
    if (d <= 2) return;  // sedí — nepřepisovat
  }
  Wire.beginTransmission(0x68);
  Wire.write(0x00);
  Wire.write(toBcd(sod % 60));
  Wire.write(toBcd((sod / 60) % 60));
  Wire.write(toBcd(sod / 3600));  // bit 6 = 0 → 24h
  if (Wire.endTransmission() == 0) Serial.println("DS3231 serizeno podle NTP");
}

bool sensorsRtcSecond(int &sod) {
  if (!wantRtc) return false;
  // čte se nejvýš 1× za 10 s (dřív při každém dotazu na čas — desítkykrát za vteřinu na I2C),
  // mezi tím se dopočítá z millis(); během měření BH1750 se nečte
  static int baseSod = -1;
  static uint32_t baseMs = 0;
  uint32_t now = millis();
  if (baseSod < 0 || (now - baseMs >= 10000 && !sensorsI2cQuiet())) {
    int s;
    if (readDs3231(s)) { baseSod = s; baseMs = now; }
    else if (baseSod < 0 || now - baseMs > 60000) { baseSod = -1; return false; }
  }
  sod = (int)((baseSod + (now - baseMs) / 1000) % 86400);
  return true;
}

static bool readAht() {
  if (!wireOk) return false;
  Wire.beginTransmission(0x38);
  Wire.write(0xAC);
  Wire.write(0x33);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  delay(80);
  if (Wire.requestFrom((int)0x38, 6) != 6) return false;
  uint8_t d[6];
  for (int i = 0; i < 6; i++) d[i] = Wire.read();
  if (d[0] & 0x80) return false;
  uint32_t rawH = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | (d[3] >> 4);
  uint32_t rawT = (((uint32_t)d[3] & 0x0F) << 16) | ((uint32_t)d[4] << 8) | d[5];
  ahtH = 100.0f * (rawH / 1048576.0f);
  ahtT = 200.0f * (rawT / 1048576.0f) - 50.0f;
  if (ahtH < 0) ahtH = 0;
  if (ahtH > 100) ahtH = 100;
  return ahtT > -40 && ahtT < 85;
}

// HTU21D/SHT21: teplota (0xF3) a vlhkost (0xF5) jsou dvě samostatná měření bez držení hodin
// (dřív neexistující příkaz 0xF6 a 4 bajty naráz → čidlo nikdy nečetlo).
static bool htuMeasure(uint8_t cmd, uint32_t waitMs, uint16_t &raw) {
  Wire.beginTransmission(0x40);
  Wire.write(cmd);
  if (Wire.endTransmission() != 0) return false;
  delay(waitMs);
  if (Wire.requestFrom((int)0x40, 3) != 3) return false;
  raw = ((uint16_t)Wire.read() << 8) | Wire.read();
  Wire.read();  // CRC
  raw &= 0xFFFC;  // spodní 2 bity jsou stav
  return true;
}

static bool readHtu() {
  if (!wireOk) return false;
  uint16_t rawT = 0, rawH = 0;
  if (!htuMeasure(0xF3, 55, rawT)) return false;
  if (!htuMeasure(0xF5, 20, rawH)) return false;
  htuT = -46.85f + 175.72f * (rawT / 65536.0f);
  htuH = -6.0f + 125.0f * (rawH / 65536.0f);
  if (htuH < 0) htuH = 0;
  if (htuH > 100) htuH = 100;
  return htuT > -40 && htuT < 125;
}

static bool resolveI2cFromBus(const Block &b, int &sda, int &scl) {
  sda = b.pin;
  scl = b.pin2;
  if (!b.busId.length()) return sda >= 0 && scl >= 0;
  for (auto &bus : gCfg.blocks) {
    if (bus.id != b.busId || bus.kind != Kind::I2cBus) continue;
    sda = bus.pin;
    scl = bus.pin2;
    return sda >= 0 && scl >= 0;
  }
  return false;
}

// Filtr zákmitů vstupů (tlačítko, dotyk TTP223, PIR, plovák…): 1) pět vzorků po 1 ms a
// většina — krátké špičky rušení (sepnutí relé, Wi‑Fi) neprojdou; 2) změna platí, až trvá
// aspoň BIN_STABLE_MS (zjistí se při dvou čteních po sobě). Prodleva ~0,1–0,2 s.
#define BIN_STABLE_MS 60
struct BinDeb { int8_t pin = -1; bool stable = false; bool cand = false; bool have = false; uint32_t since = 0; };
static BinDeb binDeb[16];

static BinDeb *binSlot(int pin) {
  for (auto &d : binDeb) if (d.pin == pin) return &d;
  for (auto &d : binDeb) if (d.pin < 0) { d = BinDeb(); d.pin = pin; return &d; }
  return nullptr;
}

bool sensorsBinaryRead(const Block &b, bool &on) {
  if (b.kind != Kind::BinarySensor || b.pin < 0) return false;
  pinMode(b.pin, INPUT_PULLUP);
  int high = 0;
  for (int i = 0; i < 5; i++) {
    if (i) delayMicroseconds(1000);
    if (digitalRead(b.pin) == HIGH) high++;
  }
  bool raw = high >= 3;
  BinDeb *d = binSlot(b.pin);
  if (d) {
    uint32_t now = millis();
    if (!d->have) { d->have = true; d->stable = raw; d->cand = raw; d->since = now; }
    else if (raw == d->stable) d->cand = raw;
    else if (raw != d->cand) { d->cand = raw; d->since = now; }
    else if (now - d->since >= BIN_STABLE_MS) d->stable = raw;
    raw = d->stable;
  }
  on = b.activeLow ? !raw : raw;
  return true;
}

static bool ads1115Read(uint8_t addr, int ch, float &volts) {
  if (!wireOk || ch < 0 || ch > 3) return false;
  if (!i2cPresent(addr)) return false;
  // vstup AINx proti GND (MUX 100+ch) — dřív (ch << 12) = rozdílové vstupy (AIN0−AIN1 …);
  // ±4,096 V, jednorázové měření, 128 vzorků/s (~8 ms; dřív 8/s = 125 ms, čekalo se jen 10 ms), komparátor vypnutý
  uint16_t cfg = (uint16_t)(0x8000 | ((4 + ch) << 12) | 0x0200 | 0x0100 | 0x0080 | 0x0003);
  Wire.beginTransmission(addr);
  Wire.write(0x01);
  Wire.write((uint8_t)(cfg >> 8));
  Wire.write((uint8_t)(cfg & 0xFF));
  if (Wire.endTransmission() != 0) return false;
  bool done = false;
  for (int i = 0; i < 6 && !done; i++) {
    delay(3);
    Wire.beginTransmission(addr);
    Wire.write(0x01);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(addr, (uint8_t)2) != 2) return false;
    done = (Wire.read() & 0x80) != 0;  // bit OS = převod hotový
    Wire.read();
  }
  if (!done) return false;
  Wire.beginTransmission(addr);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)2) != 2) return false;
  int16_t raw = (int16_t)((Wire.read() << 8) | Wire.read());
  volts = raw * 4.096f / 32768.0f;
  if (volts < 0) volts = -volts;
  return true;
}

static void muxSelect(const Block &mux, int ch) {
  if (ch < 0) ch = 0;
  if (ch > 15) ch = 15;
  int s0 = mux.pin2;
  int s1 = mux.freq;
  int s2 = mux.fadeMs;
  int s3 = mux.fadeStep;
  int en = mux.fadeStepMs;
  auto drive = [](int p, bool h) {
    if (p < 0) return;
    pinMode(p, OUTPUT);
    digitalWrite(p, h ? HIGH : LOW);
  };
  if (en >= 0) drive(en, mux.invert);  // CD74HC4067: EN aktivní v LOW (dřív HIGH = čip vypnutý)
  drive(s0, (ch & 1) != 0);
  drive(s1, (ch & 2) != 0);
  drive(s2, (ch & 4) != 0);
  drive(s3, (ch & 8) != 0);
  delayMicroseconds(200);
}

bool sensorsAnalogRead(const Block &b, float &value, bool &valid) {
  valid = false;
  value = 0;
  if (b.kind != Kind::AnalogChannel) return false;
  float raw = 0;
  const Block *hub = nullptr;
  if (!b.input.length()) {  // přímý GPIO (ADC desky) — dřív stránka volbu nabízela, deska nečetla nic
    if (b.pin < 0) return false;
    raw = readVolts(b.pin);
    goto mapped;
  }
  for (auto &x : gCfg.blocks) {
    if (x.id == b.input) {
      hub = &x;
      break;
    }
  }
  if (!hub) return false;
  if (hub->kind == Kind::Ads1115) {
    int sda = -1, scl = -1;
    if (!resolveI2cFromBus(*hub, sda, scl)) return false;
    if (!wireOk) {  // žádné jiné I2C čidlo sběrnici nezaložilo — dřív se Wire spustil, ale wireOk zůstal false a čtení vždy selhalo
      sdaPin = sda;
      sclPin = scl;
      i2cRestore();
    }
    uint8_t addr = (uint8_t)((int)hub->offset);
    // Čte se nejvýš 2× za vteřinu a ne během měření BH1750 (dřív každých 100 ms → rušilo světlo)
    // klíč = adresa + kanál (ne id karty): změna kanálu/adresy nevrátí stará data a sloty se nevyčerpají
    struct AdsMem { uint8_t addr; int8_t ch; bool used; float raw; uint32_t at; bool ok; };
    static AdsMem mem[16];
    AdsMem *m = nullptr;
    for (auto &x : mem) if (x.used && x.addr == addr && x.ch == b.channel) m = &x;
    if (!m) for (auto &x : mem) if (!x.used) { x = AdsMem{addr, (int8_t)b.channel, true, 0, 0, false}; m = &x; break; }
    if (!m) { static int rr = 0; m = &mem[rr++ & 15]; *m = AdsMem{addr, (int8_t)b.channel, true, 0, 0, false}; }
    bool fresh = m->ok && (millis() - m->at < 500 || sensorsI2cQuiet());
    if (!fresh) {
      if (sensorsI2cQuiet()) return false;
      if (!ads1115Read(addr, b.channel, raw)) { m->ok = false; return false; }
      m->raw = raw; m->at = millis(); m->ok = true;
    }
    raw = m->raw;
  } else if (hub->kind == Kind::AnalogMux) {
    if (hub->pin < 0) return false;
    muxSelect(*hub, b.channel);
    raw = (float)analogRead(hub->pin) / 4095.0f * 3.3f;
  } else {
    return false;
  }
mapped:
  float lo = b.inMin;
  float hi = b.inMax;
  if (!(hi > lo)) hi = lo + 0.01f;
  value = b.offset + b.scale * ((raw - lo) / (hi - lo));
  valid = true;
  return true;
}

void sensorsPaintLayout(const Block &disp, const String *texts, const int *xs, const int *ys, const int *ws, const int *pages, int n) {
  if (!oledOk || disp.source != "ssd1306" || !texts || !xs) return;
  memset(fb, 0, sizeof(fb));
  for (int i = 0; i < n; i++) {
    int page = pages ? pages[i] : (ys[i] < 0 ? 0 : ys[i]);
    if (page < 0 || page > 7) continue;
    String line = texts[i];
    int x = xs[i] * 6;
    int maxChars = ws ? ws[i] : 21;
    for (int c = 0; c < maxChars && c < (int)line.length(); c++) {
      drawChar(x + c * 6, page, line[c]);
    }
  }
  for (int page = 0; page < 8; page++) {
    oledCmd(0xB0 + page);
    oledCmd(0x00);
    oledCmd(0x10);
    for (int col = 0; col < 128; col += 16) {
      Wire.beginTransmission(oledAddr);
      Wire.write(0x40);
      for (int i = 0; i < 16; i++) Wire.write(fb[page * 128 + col + i]);
      if (Wire.endTransmission() != 0) {
        oledOk = false;
        return;
      }
    }
  }
}

void sensorsPaint(const Block &disp, const String *lines, int count) {
  if (!lines || count <= 0) return;
  if (disp.source == "tm1637" || disp.source == "lcd1602" || disp.source == "lcd2004" ||
      disp.source == "lcd1602_pin" || disp.source == "lcd2004_pin" || disp.source == "st7735") {
    displayDrvPaint(disp, lines, count);
    return;
  }
  if (!oledOk) return;
  memset(fb, 0, sizeof(fb));
  // Optional layout widgets: [{id,x,y,w,h}] — map sequential lines onto y rows when present
  bool usedLayout = false;
  if (disp.layoutJson.length() > 2) {
    DynamicJsonDocument lay(1024);
    if (!deserializeJson(lay, disp.layoutJson) && lay.is<JsonArray>()) {
      JsonArray arr = lay.as<JsonArray>();
      int li = 0;
      for (JsonObject w : arr) {
        if (li >= count) break;
        int y = (int)(w["y"] | li);
        if (y < 0) y = 0;
        if (y > 7) y = 7;
        // x/w reserved for future glyph offset; full-line paint for now
        paintLine(y, lines[li]);
        li++;
        usedLayout = true;
      }
    }
  }
  if (!usedLayout) {
    int n = count > 8 ? 8 : count;
    for (int i = 0; i < n; i++) paintLine(i, lines[i]);
  }
  for (int page = 0; page < 8; page++) {
    oledCmd(0xB0 + page);
    oledCmd(0x00);
    oledCmd(0x10);
    for (int col = 0; col < 128; col += 16) {
      Wire.beginTransmission(oledAddr);
      Wire.write(0x40);
      for (int i = 0; i < 16; i++) Wire.write(fb[page * 128 + col + i]);
      if (Wire.endTransmission() != 0) {
        oledOk = false;
        return;
      }
    }
  }
}

// v3: hledání zařízení na I2C — pro „Našel jsem čidlo…“ v UI.
// Když je sběrnice nastavená, hledá na ní; jinak na zadaných pinech a pak je zase uvolní.
int sensorsI2cScan(int sda, int scl, uint8_t *out, int maxOut, int &usedSda, int &usedScl) {
  bool temp = false;
  if (wireOk && sdaPin >= 0 && sclPin >= 0) {
    sda = sdaPin;
    scl = sclPin;
  } else {
    if (sda < 0 || scl < 0 || sda == scl) return -1;
    Wire.begin(sda, scl);
    Wire.setClock(100000);
    temp = true;
  }
  usedSda = sda;
  usedScl = scl;
  int n = 0;
  for (uint8_t a = 0x03; a <= 0x77 && n < maxOut; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) out[n++] = a;
  }
  if (temp) {
    Wire.end();
    pinMode(sda, INPUT);
    pinMode(scl, INPUT);
  }
  return n;
}

// Diagnostika přes sériovou linku: sken na libovolných pinech (i když je sběrnice nastavená jinak)
// a klidové úrovně SDA/SCL bez vnitřních pull-upů — modul s napájením je drží na 1.
int sensorsI2cProbe(int sda, int scl, uint8_t *out, int maxOut, int &lvSda, int &lvScl) {
  if (sda < 0 || scl < 0 || sda == scl) return -1;
  bool had = wireOk;
  Wire.end();
  pinMode(sda, INPUT);
  pinMode(scl, INPUT);
  delay(2);
  lvSda = digitalRead(sda);
  lvScl = digitalRead(scl);
  Wire.begin(sda, scl);
  Wire.setClock(100000);
  int n = 0;
  for (uint8_t a = 0x03; a <= 0x77 && n < maxOut; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) out[n++] = a;
  }
  Wire.end();
  pinMode(sda, INPUT);
  pinMode(scl, INPUT);
  if (had) {
    i2cRestore();
    bindOled();
  }
  return n;
}


