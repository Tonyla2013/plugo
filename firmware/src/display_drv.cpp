#include "display_drv.h"

#include <SPI.h>
#include <Wire.h>
#include <cstring>
#include <math.h>

// Optional Adafruit ST7735 — compile if libs present
#if __has_include(<Adafruit_ST7735.h>)
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#define ESP_OS_HAS_ST7735 1
#else
#define ESP_OS_HAS_ST7735 0
#endif

namespace {

constexpr int kTmDelayUs = 100;

void tmDelay() { delayMicroseconds(kTmDelayUs); }

void tmDrive(int pin, bool high) {
  pinMode(pin, OUTPUT);
  digitalWrite(pin, high ? HIGH : LOW);
}

void tmRelease(int pin) { pinMode(pin, INPUT_PULLUP); }

bool tmRead(int pin) { return digitalRead(pin) != LOW; }

bool tmStart(int clk, int dio) {
  tmDrive(clk, true);
  tmDrive(dio, true);
  tmDelay();
  tmDrive(dio, false);
  tmDelay();
  return true;
}

bool tmStop(int clk, int dio) {
  tmDrive(clk, false);
  tmDrive(dio, false);
  tmDelay();
  tmDrive(clk, true);
  tmDelay();
  tmDrive(dio, true);
  tmDelay();
  return true;
}

bool tmWriteByte(int clk, int dio, uint8_t value) {
  for (uint8_t bit = 0; bit < 8; bit++) {
    tmDrive(clk, false);
    tmDrive(dio, (value >> bit) & 1);
    tmDelay();
    tmDrive(clk, true);
    tmDelay();
  }
  tmDrive(clk, false);
  tmRelease(dio);
  tmDelay();
  tmDrive(clk, true);
  tmDelay();
  bool ack = !tmRead(dio);
  tmDrive(clk, false);
  tmDrive(dio, false);
  tmDelay();
  return ack;
}

bool tmWriteFrame(int clk, int dio, const uint8_t *digits, uint8_t n, uint8_t brightness) {
  if (!digits || !n || clk < 0 || dio < 0) return false;
  bool ok = tmStart(clk, dio);
  ok = tmWriteByte(clk, dio, 0x40) && ok;
  ok = tmStop(clk, dio) && ok;
  ok = tmStart(clk, dio) && ok;
  ok = tmWriteByte(clk, dio, 0xC0) && ok;
  for (uint8_t i = 0; i < n; i++) ok = tmWriteByte(clk, dio, digits[i]) && ok;
  ok = tmStop(clk, dio) && ok;
  ok = tmStart(clk, dio) && ok;
  ok = tmWriteByte(clk, dio, (uint8_t)(0x88 | (brightness & 7))) && ok;
  ok = tmStop(clk, dio) && ok;
  return ok;
}

// 7-segment encoding 0-9, blank, dash, A-F
const uint8_t kSeg[] = {
  0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
  0x00, 0x40, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71
};

uint8_t segChar(char c) {
  if (c >= '0' && c <= '9') return kSeg[c - '0'];
  if (c == '-' || c == '_') return kSeg[11];
  if (c == ' ') return kSeg[10];
  if (c >= 'A' && c <= 'F') return kSeg[12 + (c - 'A')];
  if (c >= 'a' && c <= 'f') return kSeg[12 + (c - 'a')];
  if (c == 'H' || c == 'h') return 0x76;
  if (c == 'L' || c == 'l') return 0x38;
  if (c == 'P' || c == 'p') return 0x73;
  if (c == 'C' || c == 'c') return 0x39;
  if (c == 'o' || c == 'O') return 0x5C;
  return kSeg[10];
}

void paintTm1637(int clk, int dio, const String *lines, int count) {
  if (clk < 0 || dio < 0 || !lines || count <= 0) return;
  String text = lines[0];
  text.toUpperCase();
  // Prefer digits / first 4 meaningful chars
  uint8_t dig[4] = {0, 0, 0, 0};
  int di = 0;
  for (unsigned i = 0; i < text.length() && di < 4; i++) {
    char c = text[i];
    if (c == '.' || c == ':') continue;
    dig[di++] = segChar(c);
  }
  while (di < 4) dig[di++] = 0;
  (void)tmWriteFrame(clk, dio, dig, 4, 4);
}

// ---- HD44780 via PCF8574 backpack (common 0x27 / 0x3F) ----
uint8_t lcdAddr = 0x27;
bool lcdReady = false;
int lcdCols = 16;
int lcdRows = 2;

bool lcdWriteRaw(uint8_t data) {
  Wire.beginTransmission(lcdAddr);
  Wire.write(data);
  return Wire.endTransmission() == 0;
}

void lcdPulse(uint8_t data) {
  lcdWriteRaw((uint8_t)(data | 0x0C));  // EN=1 backlight
  delayMicroseconds(1);
  lcdWriteRaw((uint8_t)((data & ~0x04) | 0x08));
  delayMicroseconds(50);
}

void lcdWrite4(uint8_t nibble, bool rs) {
  uint8_t data = (uint8_t)((nibble & 0xF0) | (rs ? 0x01 : 0x00) | 0x08);
  lcdPulse(data);
}

void lcdCmd(uint8_t cmd) {
  lcdWrite4(cmd & 0xF0, false);
  lcdWrite4((uint8_t)(cmd << 4), false);
  if (cmd == 0x01 || cmd == 0x02) delay(2);
}

void lcdData(uint8_t d) {
  lcdWrite4(d & 0xF0, true);
  lcdWrite4((uint8_t)(d << 4), true);
}

bool lcdProbe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

bool lcdInit(int cols, int rows) {
  lcdCols = cols;
  lcdRows = rows;
  lcdAddr = 0x27;
  if (!lcdProbe(lcdAddr)) {
    lcdAddr = 0x3F;
    if (!lcdProbe(lcdAddr)) {
      lcdReady = false;
      return false;
    }
  }
  delay(50);
  lcdWrite4(0x30, false);
  delay(5);
  lcdWrite4(0x30, false);
  delayMicroseconds(150);
  lcdWrite4(0x30, false);
  lcdWrite4(0x20, false);
  lcdCmd(0x28);
  lcdCmd(0x0C);
  lcdCmd(0x06);
  lcdCmd(0x01);
  delay(2);
  lcdReady = true;
  return true;
}

void lcdSetCursor(int col, int row) {
  static const uint8_t rowOff[] = {0x00, 0x40, 0x14, 0x54};
  if (row < 0) row = 0;
  if (row >= lcdRows) row = lcdRows - 1;
  lcdCmd((uint8_t)(0x80 | (rowOff[row] + col)));
}

void paintLcdI2c(int cols, int rows, const String *lines, int count) {
  // Bez mazání displeje (0x01) každou vteřinu — to problikávalo. Přepíšou se jen změněné texty, celé řádky mezerami.
  static String shown;
  String all;
  int n = count < rows ? count : rows;
  for (int r = 0; r < n; r++) { all += lines[r]; all += '\n'; }
  if (!lcdReady || lcdCols != cols || lcdRows != rows) {
    if (!lcdInit(cols, rows)) return;
    shown = "";
  }
  if (all == shown) return;
  shown = all;
  for (int r = 0; r < rows; r++) {
    lcdSetCursor(0, r);
    String line = r < n ? lines[r] : String();
    for (int c = 0; c < cols; c++) {
      char ch = c < (int)line.length() ? line[c] : ' ';
      if ((uint8_t)ch >= 128) ch = '?';
      lcdData((uint8_t)ch);
    }
  }
}

// ---- Parallel pin LCD (4-bit): pin=RS, pin2=E, members unused; uses fixed D4-D7 on channel fields not available.
// Minimal: use pin as RS, pin2 as E, and require expanderId unused. Without data pins in schema we skip.
void paintLcdPin(const Block &disp, int cols, int rows, const String *lines, int count) {
  (void)rows;
  // Schema only has pin/pin2 — full 6-pin parallel needs more GPIOs.
  // Soft-fail: log once-ish via Serial, no crash.
  static uint32_t last = 0;
  if (millis() - last > 10000) {
    last = millis();
    Serial.printf("LCD pin (%dx) needs RS/E + D4-D7; use I2C backpack source instead. pins=%d/%d lines=%d\n",
                  cols, disp.pin, disp.pin2, count);
  }
  if (lines && count > 0) Serial.printf("LCD_PIN: %s\n", lines[0].c_str());
}

#if ESP_OS_HAS_ST7735
Adafruit_ST7735 *tft = nullptr;
int tftCs = -1, tftDc = -1, tftRst = -1;
static String tftShown;

void paintSt7735(const Block &disp, const String *lines, int count) {
  int cs = disp.pin;
  int dc = disp.pin2;
  int rst = -1;
  if (cs < 0 || dc < 0) return;
  if (!tft || tftCs != cs || tftDc != dc) {
    delete tft;
    tft = new Adafruit_ST7735(cs, dc, rst);
    tftCs = cs;
    tftDc = dc;
    tftRst = rst;
    // Init may fail without HW — wrap carefully
    tft->initR(INITR_BLACKTAB);
    tft->setRotation(1);
    tft->fillScreen(ST77XX_BLACK);
    tftShown = "";
  }
  // Bez fillScreen každou vteřinu (problikávalo): text s černým pozadím přepíše starý, řádky doplněné mezerami.
  int n = count > 6 ? 6 : count;
  String all;
  for (int i = 0; i < n; i++) { all += lines[i]; all += '\n'; }
  if (all == tftShown) return;
  tftShown = all;
  tft->setTextColor(ST77XX_GREEN, ST77XX_BLACK);
  tft->setTextSize(2);
  tft->setTextWrap(false);
  for (int i = 0; i < 6; i++) {
    tft->setCursor(4, 8 + i * 16);
    String line = i < n ? lines[i] : String();
    while (line.length() < 13) line += ' ';
    tft->print(line);
  }
}
#else
void paintSt7735(const Block &disp, const String *lines, int count) {
  (void)disp;
  if (lines && count > 0) Serial.printf("ST7735(no lib): %s\n", lines[0].c_str());
}
#endif

void resetInternal() {
  lcdReady = false;
#if ESP_OS_HAS_ST7735
  delete tft;
  tft = nullptr;
  tftCs = tftDc = tftRst = -1;
#endif
}

void paint(const Block &disp, const String *lines, int count) {
  if (!lines || count <= 0) return;
  if (disp.source == "tm1637") {
    paintTm1637(disp.pin, disp.pin2, lines, count);
    return;
  }
  if (disp.source == "lcd1602") {
    paintLcdI2c(16, 2, lines, count);
    return;
  }
  if (disp.source == "lcd2004") {
    paintLcdI2c(20, 4, lines, count);
    return;
  }
  if (disp.source == "lcd1602_pin") {
    paintLcdPin(disp, 16, 2, lines, count);
    return;
  }
  if (disp.source == "lcd2004_pin") {
    paintLcdPin(disp, 20, 4, lines, count);
    return;
  }
  if (disp.source == "st7735") {
    paintSt7735(disp, lines, count);
    return;
  }
}

}  // namespace

void displayDrvReset() { resetInternal(); }

void displayDrvPaint(const Block &disp, const String *lines, int count) {
  paint(disp, lines, count);
}
