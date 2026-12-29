// ===================================================================
// Plugo v3 — nová čidla (vkládá se do sensors.cpp).
// BME280/BMP280, SCD40/41, INA219, HX711, HC-SR04, průtokoměr,
// kapacitní vlhkost půdy, plynové čidlo MQ.
// Ovladače jsou napsané přímo přes Wire / GPIO — bez dalších knihoven.
// ===================================================================

static bool wantBme = false, wantScd = false, wantIna = false, wantFlow = false, wantSht4 = false, wantUv = false;

// ---------- SHT40 / SHT41 / SHT45 (I2C 0x44 / 0x45 / 0x46) ----------
static bool sht4Ok = false, sht4Valid = false;
static uint8_t sht4Addr = 0x44;
static float sht4T = 0, sht4H = 0;

static bool sht4Cmd(uint8_t addr, uint8_t cmd, uint8_t *b, int waitMs) {
  Wire.beginTransmission(addr);
  Wire.write(cmd);
  if (Wire.endTransmission() != 0) return false;
  delay(waitMs);
  if (Wire.requestFrom((int)addr, 6) != 6) return false;
  for (int i = 0; i < 6; i++) b[i] = Wire.read();
  return crc8(b, 2) == b[2] && crc8(b + 3, 2) == b[5];
}

static void bindSht4() {
  sht4Ok = sht4Valid = false;
  if (!wireOk || !wantSht4) return;
  const uint8_t addrs[] = {0x44, 0x45, 0x46};
  uint8_t b[6];
  for (uint8_t a : addrs) {
    if (!sht4Cmd(a, 0x89, b, 2)) continue;  // sériové číslo — SHT3x tenhle příkaz nezná
    sht4Addr = a;
    sht4Ok = true;
    Serial.printf("SHT4x 0x%02X\n", a);
    return;
  }
}

static bool readSht4() {
  if (!sht4Ok) return false;
  uint8_t b[6];
  if (!sht4Cmd(sht4Addr, 0xFD, b, 10)) return false;  // vysoká přesnost, ~9 ms
  sht4T = -45.0f + 175.0f * ((((uint16_t)b[0] << 8) | b[1]) / 65535.0f);
  float h = -6.0f + 125.0f * ((((uint16_t)b[3] << 8) | b[4]) / 65535.0f);
  sht4H = h < 0 ? 0 : (h > 100 ? 100 : h);
  return true;
}

// ---------- BME280 / BMP280 (I2C 0x76 / 0x77) ----------
static bool bmeOk = false, bmeHasHum = false;
static uint8_t bmeAddr = 0x76;
static float bmeT = 0, bmeH = 0, bmeP = 0;
static bool bmeValid = false;
static struct {
  uint16_t T1; int16_t T2, T3;
  uint16_t P1; int16_t P2, P3, P4, P5, P6, P7, P8, P9;
  uint8_t H1; int16_t H2; uint8_t H3; int16_t H4, H5; int8_t H6;
} bc;

static bool i2cReadRegs(uint8_t addr, uint8_t reg, uint8_t *buf, int n) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)addr, n) != n) return false;
  for (int i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

static bool i2cWriteReg(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static void bindBme() {
  bmeOk = false;
  bmeValid = false;
  if (!wireOk || !wantBme) return;
  const uint8_t addrs[] = {0x76, 0x77};
  for (uint8_t a : addrs) {
    uint8_t id = 0;
    if (!i2cReadRegs(a, 0xD0, &id, 1)) continue;
    if (id != 0x60 && id != 0x58) continue;
    uint8_t c[26];
    if (!i2cReadRegs(a, 0x88, c, 26)) continue;
    bc.T1 = c[0] | (c[1] << 8); bc.T2 = c[2] | (c[3] << 8); bc.T3 = c[4] | (c[5] << 8);
    bc.P1 = c[6] | (c[7] << 8); bc.P2 = c[8] | (c[9] << 8); bc.P3 = c[10] | (c[11] << 8);
    bc.P4 = c[12] | (c[13] << 8); bc.P5 = c[14] | (c[15] << 8); bc.P6 = c[16] | (c[17] << 8);
    bc.P7 = c[18] | (c[19] << 8); bc.P8 = c[20] | (c[21] << 8); bc.P9 = c[22] | (c[23] << 8);
    bc.H1 = c[25];
    bmeHasHum = id == 0x60;
    if (bmeHasHum) {
      uint8_t h[7];
      if (!i2cReadRegs(a, 0xE1, h, 7)) continue;
      bc.H2 = h[0] | (h[1] << 8);
      bc.H3 = h[2];
      // 12bitové koeficienty se znaménkem: horní bajt je int8 (dřív bez znaménka → u kusů se záporným H4/H5 vlhkost 0 nebo 100 %)
      bc.H4 = (int16_t)((int16_t)(int8_t)h[3] * 16 | (h[4] & 0x0F));
      bc.H5 = (int16_t)((int16_t)(int8_t)h[5] * 16 | (h[4] >> 4));
      bc.H6 = (int8_t)h[6];
      i2cWriteReg(a, 0xF2, 0x01);  // vlhkost ×1
    }
    i2cWriteReg(a, 0xF5, 0xA0);  // standby 1 s, bez filtru
    i2cWriteReg(a, 0xF4, 0x27);  // teplota ×1, tlak ×1, normální režim
    bmeAddr = a;
    bmeOk = true;
    Serial.printf("%s 0x%02X\n", bmeHasHum ? "BME280" : "BMP280", a);
    return;
  }
}

static bool readBme() {
  if (!bmeOk) return false;
  uint8_t d[8];
  if (!i2cReadRegs(bmeAddr, 0xF7, d, 8)) return false;
  int32_t adcP = ((int32_t)d[0] << 12) | ((int32_t)d[1] << 4) | (d[2] >> 4);
  int32_t adcT = ((int32_t)d[3] << 12) | ((int32_t)d[4] << 4) | (d[5] >> 4);
  int32_t adcH = ((int32_t)d[6] << 8) | d[7];
  if (adcT == 0x80000) return false;
  double v1 = (adcT / 16384.0 - bc.T1 / 1024.0) * bc.T2;
  double v2 = (adcT / 131072.0 - bc.T1 / 8192.0);
  v2 = v2 * v2 * bc.T3;
  double tFine = v1 + v2;
  bmeT = (float)(tFine / 5120.0);
  // tlak (Bosch, plovoucí verze z datasheetu)
  v1 = tFine / 2.0 - 64000.0;
  v2 = v1 * v1 * bc.P6 / 32768.0;
  v2 = v2 + v1 * bc.P5 * 2.0;
  v2 = v2 / 4.0 + bc.P4 * 65536.0;
  v1 = (bc.P3 * v1 * v1 / 524288.0 + bc.P2 * v1) / 524288.0;
  v1 = (1.0 + v1 / 32768.0) * bc.P1;
  if (v1 != 0.0) {
    double p = 1048576.0 - adcP;
    p = (p - v2 / 4096.0) * 6250.0 / v1;
    v1 = bc.P9 * p * p / 2147483648.0;
    v2 = p * bc.P8 / 32768.0;
    p = p + (v1 + v2 + bc.P7) / 16.0;
    bmeP = (float)(p / 100.0);
  }
  if (bmeHasHum && adcH != 0x8000) {
    double h = tFine - 76800.0;
    h = (adcH - (bc.H4 * 64.0 + bc.H5 / 16384.0 * h)) *
        (bc.H2 / 65536.0 * (1.0 + bc.H6 / 67108864.0 * h * (1.0 + bc.H3 / 67108864.0 * h)));
    h = h * (1.0 - bc.H1 * h / 524288.0);
    if (h < 0) h = 0;
    if (h > 100) h = 100;
    bmeH = (float)h;
  }
  return bmeT > -40 && bmeT < 85;
}

// ---------- SCD40 / SCD41 — CO2 (I2C 0x62) ----------
static bool scdOk = false;
static float scdCo2 = 0, scdT = 0, scdH = 0;
static bool scdValid = false;
static uint32_t scdLast = 0;

static bool scdCmd(uint16_t cmd) {
  Wire.beginTransmission(0x62);
  Wire.write(cmd >> 8);
  Wire.write(cmd & 0xFF);
  return Wire.endTransmission() == 0;
}

static void bindScd() {
  scdOk = false;
  scdValid = false;
  if (!wireOk || !wantScd) return;
  if (!i2cPresent(0x62)) return;
  scdCmd(0x3F86);  // stop_periodic_measurement (kdyby běželo z minula)
  delay(500);
  if (!scdCmd(0x21B1)) return;  // start_periodic_measurement — nová hodnota každých 5 s
  scdOk = true;
  scdLast = millis();
  Serial.println("SCD40 0x62");
}

static void readScd() {
  if (!scdOk) return;
  if (millis() - scdLast < 5000) return;
  if (!scdCmd(0xE4B8)) { scdOk = false; return; }  // get_data_ready_status
  delay(1);
  if (Wire.requestFrom(0x62, 3) != 3) return;
  uint16_t st = ((uint16_t)Wire.read() << 8) | Wire.read();
  Wire.read();
  if ((st & 0x07FF) == 0) return;
  if (!scdCmd(0xEC05)) return;  // read_measurement
  delay(1);
  if (Wire.requestFrom(0x62, 9) != 9) return;
  uint8_t b[9];
  for (int i = 0; i < 9; i++) b[i] = Wire.read();
  if (crc8(b, 2) != b[2] || crc8(b + 3, 2) != b[5] || crc8(b + 6, 2) != b[8]) return;
  scdLast = millis();
  scdCo2 = (float)(((uint16_t)b[0] << 8) | b[1]);
  scdT = -45.0f + 175.0f * ((((uint16_t)b[3] << 8) | b[4]) / 65535.0f);
  scdH = 100.0f * ((((uint16_t)b[6] << 8) | b[7]) / 65535.0f);
  scdValid = scdCo2 > 0;
}

// ---------- INA219 — napětí, proud, výkon (I2C 0x40/41/44/45) ----------
static bool inaOk = false, ina226 = false;
static uint8_t inaAddr = 0x40;

static void bindIna() {
  inaOk = false;
  if (!wireOk || !wantIna) return;
  const uint8_t addrs[] = {0x40, 0x41, 0x44, 0x45};
  for (uint8_t a : addrs) {
    if ((a == 0x40 && wantHtu) || ((a == 0x44 || a == 0x45) && wantSht)) continue;  // sdílené adresy
    if ((a == 0x44 || a == 0x45) && wantSht4 && (!sht4Ok || sht4Addr == a)) continue;  // tam je (nebo bude) SHT4x
    uint8_t r[2];
    if (!i2cReadRegs(a, 0x00, r, 2)) continue;
    uint8_t id[2];
    if (i2cReadRegs(a, 0xFE, id, 2) && id[0] == 0x54 && id[1] == 0x49) {
      // INA226 (výrobce TI 0x5449): průměr 16 vzorků, 1,1 ms, nepřetržitě
      Wire.beginTransmission(a);
      Wire.write(0x00);
      Wire.write(0x45);
      Wire.write(0x27);
      if (Wire.endTransmission() != 0) continue;
      inaAddr = a;
      inaOk = ina226 = true;
      Serial.printf("INA226 0x%02X\n", a);
      return;
    }
    // 0x399F = výchozí konfigurace po zapnutí (32 V, ±320 mV, 12 bit, nepřetržitě)
    Wire.beginTransmission(a);
    Wire.write(0x00);
    Wire.write(0x39);
    Wire.write(0x9F);
    if (Wire.endTransmission() != 0) continue;
    inaAddr = a;
    inaOk = true;
    ina226 = false;
    Serial.printf("INA219 0x%02X\n", a);
    return;
  }
}

static bool readIna(float &volts, float &mA) {
  if (!inaOk) return false;
  uint8_t s[2], v[2];
  if (!i2cReadRegs(inaAddr, 0x01, s, 2) || !i2cReadRegs(inaAddr, 0x02, v, 2)) return false;
  int16_t shunt = (int16_t)((s[0] << 8) | s[1]);  // 10 µV na dílek
  uint16_t bus = (uint16_t)((v[0] << 8) | v[1]);
  if (ina226) {
    volts = bus * 0.00125f;  // 1,25 mV na dílek
    mA = shunt * 0.025f;     // 2,5 µV na dílek, bočník 0,1 Ω
    return true;
  }
  volts = (bus >> 3) * 0.004f;
  mA = shunt * 0.1f;  // bočník 0,1 Ω
  return true;
}

// ---------- LTR390 — UV index (I2C 0x53) ----------
static bool uvOk = false, uvValid = false;
static float uvIndex = 0;

static void bindUv() {
  uvOk = uvValid = false;
  if (!wireOk || !wantUv) return;
  uint8_t id = 0;
  if (!i2cReadRegs(0x53, 0x06, &id, 1) || (id & 0xF0) != 0xB0) return;
  i2cWriteReg(0x53, 0x04, 0x04);  // 20 bitů, měření každých 500 ms
  i2cWriteReg(0x53, 0x05, 0x04);  // zesílení ×18
  i2cWriteReg(0x53, 0x00, 0x0A);  // režim UV, zapnuto
  uvOk = true;
  Serial.println("LTR390 0x53");
}

static bool readUv() {
  if (!uvOk) return false;
  uint8_t d[3];
  if (!i2cReadRegs(0x53, 0x10, d, 3)) return false;
  uint32_t raw = ((uint32_t)(d[2] & 0x0F) << 16) | ((uint32_t)d[1] << 8) | d[0];
  uvIndex = raw / 2300.0f;  // citlivost při ×18 a 20 bitech (datasheet LTR390)
  return true;
}

// Rozpuštěný kyslík — nasycení vody kyslíkem (mg/l) při 0…40 °C
static const float kDoSat[41] = {14.46f, 14.22f, 13.82f, 13.44f, 13.09f, 12.74f, 12.42f, 12.11f, 11.81f, 11.53f, 11.26f,
                                 11.01f, 10.77f, 10.53f, 10.30f, 10.08f, 9.86f, 9.66f, 9.46f, 9.27f, 9.08f, 8.90f,
                                 8.73f, 8.57f, 8.41f, 8.25f, 8.11f, 7.96f, 7.82f, 7.69f, 7.56f, 7.43f, 7.30f,
                                 7.18f, 7.07f, 6.95f, 6.84f, 6.73f, 6.63f, 6.53f, 6.41f};

// Směrovka větru (SparkFun/Misol, 10 kΩ na 3,3 V): napětí → stupně
static const float kVaneV[16] = {2.53f, 1.31f, 1.49f, 0.27f, 0.30f, 0.21f, 0.59f, 0.41f, 0.93f, 0.79f, 2.03f, 1.93f, 3.05f, 2.67f, 2.86f, 2.26f};

// ---------- Čidla na sériové lince (UART): PZEM-004T, PMS5003, LD2410 ----------
// pin = RX desky (TX čidla), pin2 = TX desky (RX čidla). Nejvýš 2 zařízení (UART1, UART2 kde je).
struct UartDev {
  String type;
  int rx = -1, tx = -1;
  HardwareSerial *ser = nullptr;
  uint8_t buf[64];
  int len = 0;
  float v[6] = {0, 0, 0, 0, 0, 0};
  uint32_t okAt = 0;
};
static UartDev uarts[2];
static HardwareSerial *uartPorts[2] = {nullptr, nullptr};
static const int kUartMax = SOC_UART_NUM > 2 ? 2 : 1;

static bool isUartSource(const String &s) { return s == "pzem" || s == "pms5003" || s == "ld2410"; }

static uint16_t modbusCrc(const uint8_t *d, int n) {
  uint16_t crc = 0xFFFF;
  for (int i = 0; i < n; i++) {
    crc ^= d[i];
    for (int k = 0; k < 8; k++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

static void bindUarts() {
  for (int i = 0; i < 2; i++) {
    if (uarts[i].ser) uarts[i].ser->end();
    uarts[i] = UartDev();
  }
  int n = 0;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Sensor || !isUartSource(b.source) || b.pin < 0 || b.pin2 < 0) continue;
    bool dup = false;
    for (int i = 0; i < n; i++) if (uarts[i].rx == b.pin || uarts[i].tx == b.pin2) dup = true;
    if (dup || n >= kUartMax) continue;
    UartDev &u = uarts[n];
    u.type = b.source;
    u.rx = b.pin;
    u.tx = b.pin2;
    if (!uartPorts[n]) uartPorts[n] = new HardwareSerial(n + 1);
    u.ser = uartPorts[n];
    u.ser->setRxBufferSize(512);
    uint32_t baud = b.source == "ld2410" ? 256000 : 9600;
    u.ser->begin(baud, SERIAL_8N1, u.rx, u.tx);
    Serial.printf("UART%d %s RX%d TX%d\n", n + 1, b.source.c_str(), u.rx, u.tx);
    n++;
  }
}

static void pollPzem(UartDev &u) {
  while (u.ser->available() && u.len < (int)sizeof(u.buf)) u.buf[u.len++] = u.ser->read();
  // odpověď na minulý dotaz: F8 04 14 + 20 bajtů + CRC
  if (u.len >= 25 && u.buf[1] == 0x04 && u.buf[2] == 0x14) {
    uint16_t crc = modbusCrc(u.buf, 23);
    if ((crc & 0xFF) == u.buf[23] && (crc >> 8) == u.buf[24]) {
      auto reg = [&](int i) { return (uint32_t)((u.buf[3 + i * 2] << 8) | u.buf[4 + i * 2]); };
      u.v[0] = reg(0) * 0.1f;                         // V
      u.v[1] = (reg(1) | (reg(2) << 16)) * 0.001f;    // A
      u.v[2] = (reg(3) | (reg(4) << 16)) * 0.1f;      // W
      u.v[3] = (reg(5) | (reg(6) << 16)) / 1000.0f;   // kWh
      u.v[4] = reg(7) * 0.1f;                         // Hz
      u.v[5] = reg(8) * 0.01f;                        // účiník
      u.okAt = millis();
    }
  }
  while (u.ser->available()) u.ser->read();
  u.len = 0;
  uint8_t q[8] = {0xF8, 0x04, 0x00, 0x00, 0x00, 0x0A, 0, 0};
  uint16_t crc = modbusCrc(q, 6);
  q[6] = crc & 0xFF;
  q[7] = crc >> 8;
  u.ser->write(q, 8);
}

static void pollPms(UartDev &u) {
  // bere poslední celý rámec 42 4D (32 bajtů) z toho, co přišlo
  uint8_t f[32];
  int have = 0;
  while (u.ser->available()) {
    uint8_t c = u.ser->read();
    if (have == 0 && c != 0x42) continue;
    if (have == 1 && c != 0x4D) { have = 0; continue; }
    f[have++] = c;
    if (have < 32) continue;
    have = 0;
    uint16_t sum = 0;
    for (int i = 0; i < 30; i++) sum += f[i];
    if (sum != ((f[30] << 8) | f[31])) continue;
    u.v[0] = (f[12] << 8) | f[13];  // PM2,5 (atmosférické)
    u.v[1] = (f[10] << 8) | f[11];  // PM1
    u.v[2] = (f[14] << 8) | f[15];  // PM10
    u.okAt = millis();
  }
}

static void pollLd2410(UartDev &u) {
  // základní rámec: F4 F3 F2 F1, délka, 02 AA, stav, pohyb cm, energie, klid cm, energie, cíl cm, 55 00, F8 F7 F6 F5
  static const uint8_t head[4] = {0xF4, 0xF3, 0xF2, 0xF1};
  uint8_t f[24];
  int have = 0;
  while (u.ser->available()) {
    uint8_t c = u.ser->read();
    if (have < 4) {
      if (c == head[have]) f[have++] = c;
      else have = c == head[0] ? 1 : 0;
      continue;
    }
    f[have++] = c;
    if (have < 23) continue;
    have = 0;
    if (f[6] != 0x02 || f[7] != 0xAA || f[17] != 0x55) continue;
    uint8_t st = f[8];
    u.v[0] = st ? (float)(f[15] | (f[16] << 8)) : 0;  // vzdálenost cíle cm (0 = nikdo)
    u.v[1] = st ? 1 : 0;                              // někdo je tu
    u.v[2] = (st & 1) ? 1 : 0;                        // pohyb
    u.okAt = millis();
  }
}

static void pollUarts() {
  for (auto &u : uarts) {
    if (!u.ser) continue;
    if (u.type == "pzem") pollPzem(u);
    else if (u.type == "pms5003") pollPms(u);
    else if (u.type == "ld2410") pollLd2410(u);
  }
}

static UartDev *uartOf(const Block &b) {
  for (auto &u : uarts) if (u.ser && u.rx == b.pin && u.tx == b.pin2 && u.type == b.source) return &u;  // jiný typ na stejných pinech = nic
  return nullptr;
}

// ---------- Termočlánek MAX31855 a PT100/PT1000 MAX31865 (SPI programově) ----------
// pin = SO (data z čidla), pin2 = SCK, pin3 = CS, pin4 = SDI (jen MAX31865)
static void spiPins(const Block &b) {
  pinMode(b.pin, INPUT);
  pinMode(b.pin2, OUTPUT);
  pinMode(b.pin3, OUTPUT);
  if (b.pin4 >= 0) pinMode(b.pin4, OUTPUT);
  digitalWrite(b.pin3, HIGH);
}

static bool readMax31855(const Block &b, float &tc, uint8_t &fault) {
  if (b.pin < 0 || b.pin2 < 0 || b.pin3 < 0) return false;
  spiPins(b);
  digitalWrite(b.pin2, LOW);
  digitalWrite(b.pin3, LOW);
  delayMicroseconds(2);
  uint32_t d = 0;
  for (int i = 0; i < 32; i++) {
    digitalWrite(b.pin2, LOW);
    delayMicroseconds(2);
    d = (d << 1) | (digitalRead(b.pin) ? 1 : 0);
    digitalWrite(b.pin2, HIGH);
    delayMicroseconds(2);
  }
  digitalWrite(b.pin2, LOW);
  digitalWrite(b.pin3, HIGH);
  if (d == 0 || d == 0xFFFFFFFF) { fault = 8; return false; }  // nic nepřipojeno
  fault = d & 0x07;
  if (d & 0x10000) return false;
  tc = ((int32_t)d >> 18) * 0.25f;
  return true;
}

static uint8_t spi65Byte(const Block &b, uint8_t out) {
  uint8_t in = 0;
  for (int i = 7; i >= 0; i--) {
    digitalWrite(b.pin2, HIGH);
    digitalWrite(b.pin4, (out >> i) & 1);
    delayMicroseconds(2);
    digitalWrite(b.pin2, LOW);
    delayMicroseconds(2);
    in = (in << 1) | (digitalRead(b.pin) ? 1 : 0);
  }
  return in;
}

static bool readMax31865(const Block &b, float &tc, uint8_t &fault) {
  if (b.pin < 0 || b.pin2 < 0 || b.pin3 < 0 || b.pin4 < 0) return false;
  spiPins(b);
  digitalWrite(b.pin2, LOW);
  // konfigurace: VBIAS, automatické měření, 50 Hz filtr, 3vodič podle mode. Zapisuje se jen při
  // změně (nebo po poruše se smazáním chyby) — dřív se chyba mazala před každým čtením a přerušený
  // drát se nikdy neohlásil (ukazoval nesmyslnou teplotu).
  uint8_t cfg = 0xC1 | (b.mode == "3w" ? 0x10 : 0);
  static int8_t cfgCs[4] = {-1, -1, -1, -1};
  static uint8_t cfgVal[4];
  int slot = -1;
  for (int i = 0; i < 4 && slot < 0; i++) if (cfgCs[i] == b.pin3) slot = i;
  if (slot < 0) for (int i = 0; i < 4 && slot < 0; i++) if (cfgCs[i] < 0) slot = i;
  if (slot < 0) slot = 0;
  auto writeCfg = [&](uint8_t v) {
    digitalWrite(b.pin3, LOW);
    spi65Byte(b, 0x80);
    spi65Byte(b, v);
    digitalWrite(b.pin3, HIGH);
    delayMicroseconds(5);
  };
  if (cfgCs[slot] != b.pin3 || cfgVal[slot] != cfg) {
    writeCfg(cfg | 0x02);
    cfgCs[slot] = b.pin3;
    cfgVal[slot] = cfg;
    delay(70);  // první převod (50 Hz filtr ~ 63 ms)
  }
  digitalWrite(b.pin3, LOW);
  spi65Byte(b, 0x01);
  uint8_t hi = spi65Byte(b, 0xFF);
  uint8_t lo = spi65Byte(b, 0xFF);
  digitalWrite(b.pin3, HIGH);
  uint16_t raw = ((uint16_t)hi << 8) | lo;
  if (raw == 0xFFFF || raw == 0) { fault = 8; cfgCs[slot] = -1; return false; }
  if (raw & 1) {
    // porucha: přečti registr chyb (0x07 — přerušený / zkratovaný drát, přepětí) a smaž ji pro další čtení
    digitalWrite(b.pin3, LOW);
    spi65Byte(b, 0x07);
    uint8_t f = spi65Byte(b, 0xFF);
    digitalWrite(b.pin3, HIGH);
    fault = f ? f : 1;
    writeCfg(cfg | 0x02);
    return false;
  }
  fault = 0;
  float rref = b.kh > 1 ? b.kh : 430.0f;
  float r0 = rref > 2000 ? 1000.0f : 100.0f;
  float rt = (raw >> 1) * rref / 32768.0f;
  const float A = 3.9083e-3f, B = -5.775e-7f;
  float z = A * A - 4 * B * (1 - rt / r0);
  float t = z > 0 ? (-A + sqrtf(z)) / (2 * B) : -300;
  if (t < 0) {  // pod nulou polynom (Callendar–Van Dusen přibližně)
    float rp = rt / r0 * 100.0f;
    t = -242.02f + 2.2228f * rp + 2.5859e-3f * rp * rp - 4.8260e-6f * rp * rp * rp - 2.8183e-8f * rp * rp * rp * rp + 1.5243e-10f * rp * rp * rp * rp * rp;
  }
  if (t < -200 || t > 850) { fault = 0x80; return false; }  // mimo rozsah PT100 = drát / odpor nesedí
  tc = t;
  return true;
}

// ---------- HX711 — váha (DT = pin, SCK = pin2) ----------
static float hxEma[32];

static bool readHx711(int dt, int sck, long &raw) {
  pinMode(dt, INPUT);
  pinMode(sck, OUTPUT);
  uint32_t t0 = millis();
  while (digitalRead(dt) == HIGH) {  // převodník je hotový, když DT spadne do 0
    if (millis() - t0 > 150) return false;
    delay(1);
  }
  uint32_t v = 0;
  noInterrupts();
  for (int i = 0; i < 24; i++) {
    digitalWrite(sck, HIGH);
    delayMicroseconds(1);
    v = (v << 1) | (digitalRead(dt) ? 1u : 0u);
    digitalWrite(sck, LOW);
    delayMicroseconds(1);
  }
  digitalWrite(sck, HIGH);  // 25. pulz = kanál A, zisk 128
  delayMicroseconds(1);
  digitalWrite(sck, LOW);
  interrupts();
  if (v & 0x800000) v |= 0xFF000000;  // znaménko
  raw = (long)(int32_t)v;
  return raw != -1 && raw != 0x7FFFFF;
}

// ---------- HC-SR04 — ultrazvuk (Trig = pin, Echo = pin2) ----------
static float readSonar(int trig, int echo) {
  pinMode(trig, OUTPUT);
  pinMode(echo, INPUT);
  digitalWrite(trig, LOW);
  delayMicroseconds(3);
  digitalWrite(trig, HIGH);
  delayMicroseconds(10);
  digitalWrite(trig, LOW);
  unsigned long us = pulseIn(echo, HIGH, 26000);
  if (us == 0) return NAN;
  float cm = us / 58.0f;
  if (cm < 2 || cm > 400) return NAN;
  return cm;
}

// ---------- Průtokoměr — pulzy na přerušení ----------
static volatile uint32_t flowCount[4];
static int flowPins[4] = {-1, -1, -1, -1};
static uint32_t flowSeen[4];
static uint32_t flowAt[4];
static float flowTotal[4];
static float flowRate[4];

static void IRAM_ATTR flowIsr(void *arg) { (*(volatile uint32_t *)arg)++; }
static bool isPulseSource(const String &s) { return s == "flow" || s == "counter"; }

/* ---------- v3.1 Otočný knoflík (enkodér KY-040) ----------
 * A = pin, B = pin2, tlačítko = pin3 (nepovinné). Kvadratura v přerušení (oba kanály, obě hrany).
 * Hodnota inMin…inMax, krok scale na cvaknutí, v4 = impulzů na cvaknutí (KY-040: 4).
 * Stisk přepne zapnuto/vypnuto — vypnutý knoflík hlásí inMin (stmívač: zhasnuto). */
#include "board.h"
struct EncMem {
  volatile int32_t raw = 0;
  volatile uint8_t st = 0;
  int a = -1, b = -1, btn = -1;
  int32_t seenDet = 0;
  float value = 0;
  bool on = true;
  bool btnPrev = true;
  uint32_t btnAt = 0;
  bool used = false;
};
static EncMem encs[2];
static inline int IRAM_ATTR gpioIn(int pin) { return boardGpioRead(pin); }
static void IRAM_ATTR encIsr(void *arg) {
  static const DRAM_ATTR int8_t q[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  EncMem *e = (EncMem *)arg;
  uint8_t s = (uint8_t)(((e->st << 2) | (gpioIn(e->a) << 1) | gpioIn(e->b)) & 0x0f);
  e->raw += q[s];
  e->st = s & 3;
}
static void bindEnc() {
  for (auto &e : encs) {
    if (!e.used) continue;
    detachInterrupt(digitalPinToInterrupt(e.a));
    detachInterrupt(digitalPinToInterrupt(e.b));
    e.used = false;
  }
  int n = 0;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Sensor || b.source != "encoder" || b.pin < 0 || b.pin2 < 0 || n >= 2) continue;
    EncMem &e = encs[n++];
    e = EncMem();
    e.used = true;
    e.a = b.pin;
    e.b = b.pin2;
    e.btn = b.pin3;
    pinMode(e.a, INPUT_PULLUP);
    pinMode(e.b, INPUT_PULLUP);
    if (e.btn >= 0) pinMode(e.btn, INPUT_PULLUP);
    e.st = (uint8_t)((digitalRead(e.a) << 1) | digitalRead(e.b));
    e.value = b.offset;
    attachInterruptArg(digitalPinToInterrupt(e.a), encIsr, &e, CHANGE);
    attachInterruptArg(digitalPinToInterrupt(e.b), encIsr, &e, CHANGE);
  }
}
static EncMem *encOf(int pin) {
  for (auto &e : encs) if (e.used && e.a == pin) return &e;
  return nullptr;
}
static void encUpdate(const Block &b, EncMem &e, uint32_t now) {
  int cpd = (int)b.v4;
  if (cpd < 1) cpd = 4;
  int32_t det = e.raw / cpd;
  int32_t d = det - e.seenDet;
  if (d) {
    e.seenDet = det;
    float v = e.value + (b.invert ? -d : d) * b.scale;
    float lo = b.inMin < b.inMax ? b.inMin : b.inMax;
    float hi = b.inMin < b.inMax ? b.inMax : b.inMin;
    e.value = v < lo ? lo : (v > hi ? hi : v);
    if (!e.on && e.btn >= 0) e.on = true;  // otočením se zase „rozsvítí“
  }
  if (e.btn >= 0) {
    bool up = digitalRead(e.btn) == HIGH;
    if (!up && e.btnPrev && now - e.btnAt > 60) {
      e.on = !e.on;
      e.btnAt = now;
    }
    if (up != e.btnPrev) e.btnAt = up ? e.btnAt : now;
    e.btnPrev = up;
  }
}
static void encFill(const Block &b, EncMem &e, Reading &r) {
  float lo = b.inMin < b.inMax ? b.inMin : b.inMax;
  r.value = e.on ? e.value : lo;
  r.extra = e.value;
  r.hasExtra = true;
  r.valid = true;
}

static void bindFlow() {
  for (int i = 0; i < 4; i++) {
    if (flowPins[i] >= 0) detachInterrupt(digitalPinToInterrupt(flowPins[i]));
    flowPins[i] = -1;
  }
  if (!wantFlow) return;
  int n = 0;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Sensor || !isPulseSource(b.source) || b.pin < 0 || n >= 4) continue;
    pinMode(b.pin, INPUT_PULLUP);
    flowCount[n] = 0;
    flowSeen[n] = 0;
    flowAt[n] = millis();
    flowTotal[n] = 0;
    flowRate[n] = 0;
    flowPins[n] = b.pin;
    attachInterruptArg(digitalPinToInterrupt(b.pin), flowIsr, (void *)&flowCount[n], FALLING);
    n++;
  }
}

static int flowIndex(int pin) {
  for (int i = 0; i < 4; i++) if (flowPins[i] == pin) return i;
  return -1;
}

static void pollFlow(int ix, float pulsesPerLiter) {
  uint32_t now = millis();
  uint32_t c = flowCount[ix];
  uint32_t d = c - flowSeen[ix];
  uint32_t dt = now - flowAt[ix];
  if (dt < 500) return;
  flowSeen[ix] = c;
  flowAt[ix] = now;
  float liters = d / pulsesPerLiter;
  flowTotal[ix] += liters;
  flowRate[ix] = liters * 60000.0f / dt;
}

// ---------- společné: wants, bind, čtení ----------
static void v3ScanWants() {
  wantBme = wantScd = wantIna = wantFlow = wantSht4 = wantUv = false;
  for (auto &b : gCfg.blocks) {
    if (b.kind != Kind::Sensor) continue;
    if (b.source == "bme280") wantBme = true;
    else if (b.source == "scd40") wantScd = true;
    else if (b.source == "ina219") wantIna = true;
    else if (b.source == "sht4x") wantSht4 = true;
    else if (b.source == "ina226") wantIna = true;
    else if (b.source == "ltr390") wantUv = true;
    else if (isPulseSource(b.source)) wantFlow = true;
  }
}

static bool v3Missing() {
  return (wantBme && !bmeOk) || (wantScd && !scdOk) || (wantIna && !inaOk) || (wantSht4 && !sht4Ok) || (wantUv && !uvOk);
}

static void v3TryInits() {
  if (wantBme && !bmeOk) bindBme();
  if (wantScd && !scdOk) bindScd();
  if (wantSht4 && !sht4Ok) bindSht4();  // dřív než INA: obě umí 0x44/0x45 a zápis INA by SHT4x zmátl
  if (wantIna && !inaOk) bindIna();
  if (wantUv && !uvOk) bindUv();
}

static void v3Rebind() {
  bmeOk = scdOk = inaOk = sht4Ok = uvOk = false;
  bmeValid = scdValid = sht4Valid = uvValid = false;
  for (int i = 0; i < 32; i++) hxEma[i] = NAN;
  bindFlow();
  bindEnc();
  bindUarts();
}

static void v3PollShared() {
  pollUarts();
  if (wantBme) {
    bmeValid = readBme();
    static uint8_t bmeFails = 0;  // po výpadku (odpojený kabel, restart čidla) ho znovu najít a nastavit
    bmeFails = bmeValid ? 0 : (bmeFails < 255 ? bmeFails + 1 : 255);
    if (bmeOk && bmeFails >= 3) { bmeOk = false; bmeFails = 0; }
  }
  if (wantScd) readScd();
  if (wantSht4) {
    sht4Valid = readSht4();
    if (!sht4Valid) sht4Ok = false;  // zkus ho příště najít znovu
  }
  if (wantUv) {
    uvValid = readUv();
    if (!uvValid) uvOk = false;
  }
}

static float clampPct(float v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }

/** Přečte nové čidlo do r. Vrací true, když blok patří v3. */
static bool v3Read(Block &b, int ix, Reading &r) {
  const String &s = b.source;
  if (s == "bme280") {
    if (!bmeValid) return true;
    if (b.metric == "hum") {
      if (!bmeHasHum) return true;
      r.value = clampPct(bmeH + b.offset);
    } else if (b.metric == "press") r.value = bmeP + b.offset;
    else r.value = bmeT + b.offset;
    r.valid = true;
    return true;
  }
  if (s == "scd40") {
    if (!scdValid) return true;
    if (b.metric == "hum") r.value = clampPct(scdH + b.offset);
    else if (b.metric == "temp") r.value = scdT + b.offset;
    else r.value = scdCo2 + b.offset;
    r.valid = true;
    return true;
  }
  if (s == "sht4x") {
    if (!sht4Valid) return true;
    r.value = b.metric == "hum" ? clampPct(sht4H + b.offset) : sht4T + b.offset;
    r.valid = true;
    return true;
  }
  if (s == "orp") {
    // DFRobot Gravity ORP (SEN0165), modul na 5 V: ORP [mV] = 2000 − Uout [mV]. offset = kalibrace.
    float volts = readVolts(b.pin);
    if (volts < 0.01f) return true;  // 0 V = odpojeno
    r.value = 2000.0f - volts * 1000.0f + b.offset;
    r.extra = volts;
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "ec") {
    // DFRobot Gravity EC K=1 (DFR0300): EC [µS/cm] = U [mV] / 164 × 1000 × K, kompenzace na 25 °C.
    float volts = readVolts(b.pin);
    float temp = ambient();
    float coef = 1.0f + 0.0185f * (temp - 25.0f);
    if (coef < 0.1f) coef = 0.1f;
    float ec = volts * 1000.0f / 164.0f * 1000.0f * b.scale / coef;
    if (ec < 0) ec = 0;
    if (b.metric == "sal") r.value = ec * 0.00064f;  // salinita ‰ (orientačně, mořská voda)
    else if (b.metric == "ms") r.value = ec / 1000.0f;
    else r.value = ec;
    r.extra = volts;
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (isUartSource(s)) {
    UartDev *u = uartOf(b);
    if (!u || !u->okAt || millis() - u->okAt > 15000) return true;  // nic nepřišlo
    const String &m = b.metric;
    if (s == "pzem") r.value = m == "volt" ? u->v[0] : m == "curr" ? u->v[1] : m == "energy" ? u->v[3] : m == "freq" ? u->v[4] : m == "pf" ? u->v[5] : u->v[2];
    else if (s == "pms5003") r.value = m == "pm1" ? u->v[1] : m == "pm10" ? u->v[2] : u->v[0];
    else r.value = m == "pres" ? u->v[1] : m == "move" ? u->v[2] : u->v[0];
    if (s == "pzem" && (m == "volt" || m == "curr" || m == "power")) r.value += b.offset;
    r.valid = true;
    return true;
  }
  if (s == "max31855" || s == "max31865") {
    float t = 0;
    uint8_t fault = 0;
    bool ok = s == "max31855" ? readMax31855(b, t, fault) : readMax31865(b, t, fault);
    r.extra = fault;
    r.hasExtra = true;
    if (!ok) return true;
    r.value = t + b.offset;
    r.valid = true;
    return true;
  }
  if (s == "ltr390") {
    if (!uvValid) return true;
    r.value = uvIndex * b.scale;
    r.valid = true;
    return true;
  }
  if (s == "level") {
    // tlakový snímač 0–5 V přes dělič: v7 = napětí při prázdné nádrži, v4 = při plné, kh = výška plné (cm)
    float volts = readVolts(b.pin);
    if (volts < 0.02f) return true;  // 0 V = odpojeno
    float span = b.v4 - b.v7;
    if (fabsf(span) < 0.05f) span = 0.05f;
    float frac = (volts - b.v7) / span;
    if (frac < 0) frac = 0;
    r.value = b.metric == "pct" ? (frac > 1 ? 100 : frac * 100.0f) : frac * b.kh + b.offset;
    r.extra = volts;
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "do") {
    // DFRobot Gravity DO (SEN0237): v4 = napětí sondy na vzduchu (nasycení) při teplotě kh °C
    float volts = readVolts(b.pin);
    if (volts < 0.005f) return true;
    float t = ambient();
    int ti = (int)lroundf(t);
    if (ti < 0) ti = 0;
    if (ti > 40) ti = 40;
    float vsat = b.v4 * 1000.0f + 35.0f * (t - b.kh);  // mV, sonda je citlivější v teple
    if (vsat < 50) vsat = 50;
    float mv = volts * 1000.0f;
    r.value = b.metric == "pct" ? mv / vsat * 100.0f : mv * kDoSat[ti] / vsat;
    r.extra = volts;
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "winddir") {
    float volts = readVolts(b.pin);
    if (volts < 0.1f) return true;  // odpojeno nebo zkrat
    int best = 0;
    float bd = 99;
    for (int i = 0; i < 16; i++) {
      float d = fabsf(volts - kVaneV[i]);
      if (d < bd) { bd = d; best = i; }
    }
    float deg = best * 22.5f + b.offset;
    while (deg < 0) deg += 360;
    while (deg >= 360) deg -= 360;
    r.value = deg;
    r.extra = volts;
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "ina219" || s == "ina226") {
    float v = 0, mA = 0;
    if (!readIna(v, mA)) { inaOk = false; return true; }
    mA *= b.scale;
    if (b.metric == "volt") r.value = v + b.offset;
    else if (b.metric == "power") r.value = fabsf(v * mA);
    else r.value = mA + b.offset;
    r.valid = true;
    return true;
  }
  if (s == "soil") {
    // v4 = napětí na suchu, v7 = napětí ve vodě (kapacitní čidlo: víc vody = nižší napětí)
    float volts = readVolts(b.pin);
    float span = b.v4 - b.v7;
    if (span < 0.1f) span = 0.1f;
    r.value = clampPct((b.v4 - volts) / span * 100.0f + b.offset);
    r.extra = volts;
    r.hasExtra = true;
    r.valid = volts > 0.02f;  // 0 V = odpojeno
    return true;
  }
  if (s == "mq") {
    float volts = readVolts(b.pin);
    r.value = clampPct(volts / 3.3f * 100.0f * b.scale + b.offset);
    r.extra = volts;
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "hx711") {
    long raw = 0;
    if (b.pin < 0 || b.pin2 < 0 || !readHx711(b.pin, b.pin2, raw)) return true;
    float g = ((float)raw - b.kh) / (b.scale == 0 ? 1.0f : b.scale) + b.offset;
    hxEma[ix] = isnan(hxEma[ix]) ? g : 0.3f * g + 0.7f * hxEma[ix];
    r.value = hxEma[ix];
    r.extra = (float)raw;  // surová hodnota — UI z ní dělá „táru“
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "hcsr04") {
    if (b.pin < 0 || b.pin2 < 0) return true;
    float cm = readSonar(b.pin, b.pin2);
    if (isnan(cm)) return true;
    distanceFill(b, cm + b.offset, r);
    return true;
  }
  if (s == "encoder") {
    EncMem *e = encOf(b.pin);
    if (e) encFill(b, *e, r);
    return true;
  }
  if (s == "counter") {
    // čítač pulzů: scale = pulzů na jednotku; metric total / min / hour
    int fi = flowIndex(b.pin);
    if (fi < 0) return true;
    pollFlow(fi, b.scale > 0 ? b.scale : 1.0f);
    r.value = b.metric == "total" ? flowTotal[fi] : (b.metric == "hour" ? flowRate[fi] * 60.0f : flowRate[fi]);
    // anemometr: rychlost větru v m/s = jednotek za minutu / 60 (scale = pulzů na 1 m)
    if (b.mode == "wind" && b.metric != "total") r.value = flowRate[fi] / 60.0f;
    r.extra = flowTotal[fi];
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  if (s == "flow") {
    int fi = flowIndex(b.pin);
    if (fi < 0) return true;
    pollFlow(fi, b.scale < 1 ? 450.0f : b.scale);
    r.value = flowRate[fi];
    r.extra = flowTotal[fi];  // litrů od spuštění
    r.hasExtra = true;
    r.valid = true;
    return true;
  }
  return false;
}

static const char *v3Unit(const Block &b) {
  const String &s = b.source;
  if (b.metric == "hum") return "%";
  if (b.metric == "temp") return "C";
  if (s == "bme280") return b.metric == "press" ? "hPa" : "C";
  if (s == "scd40") return "ppm";
  if (s == "sht4x") return "C";
  if (s == "orp") return "mV";
  if (s == "ec") return b.metric == "sal" ? "ppt" : (b.metric == "ms" ? "mS/cm" : "uS/cm");
  if (s == "counter" && b.mode == "rain") return b.metric == "hour" ? "mm/h" : "mm";
  if (s == "counter" && b.mode == "wind") return b.metric == "total" ? "m" : "m/s";
  if (s == "ltr390") return "UVI";
  if (s == "max31855" || s == "max31865") return "C";
  if (s == "pms5003") return "ug/m3";
  if (s == "ld2410") return b.metric == "pres" || b.metric == "move" ? "" : "cm";
  if (s == "pzem") return b.metric == "volt" ? "V" : b.metric == "curr" ? "A" : b.metric == "energy" ? "kWh" : b.metric == "freq" ? "Hz" : b.metric == "pf" ? "" : "W";
  if (s == "level") return b.metric == "pct" ? "%" : "cm";
  if (s == "do") return b.metric == "pct" ? "%" : "mg/l";
  if (s == "winddir") return "deg";
  if (s == "ina219" || s == "ina226") return b.metric == "volt" ? "V" : (b.metric == "power" ? "mW" : "mA");
  if (s == "soil" || s == "mq" || s == "sound" || s == "joystick") return "%";
  if (s == "pulse") return "bpm";
  if (s == "ir") return "";
  if (s == "hx711") return "g";
  if (s == "hcsr04") return b.mode == "pct" ? "%" : "cm";
  if (s == "flow") return "l/min";
  return nullptr;
}
