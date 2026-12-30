/*
 * MOTOALERTO - 480x320 Touchscreen TFT SD-Card UI Starter Sketch
 * Target: ESP32 + 3.5" SPI TFT (ILI9488 / ST7796S) + microSD (FAT32)
 * Libraries: TFT_eSPI, SD, SPI
 *
 * Setup:
 *   1. Format microSD card as FAT32.
 *   2. Copy the CONTENTS of SD_CARD_ROOT/ directly to the SD card root:
 *        /UI/HOME.BMP ... /UI/DONE_ALL.BMP
 *        /WIRE/HOME.BMP ... (optional blueprint wireframe mode)
 *        /RGB565/HOME.BIN ... (optional faster raw loader)
 *        /ICONS/*.BMP
 *   3. Set USE_WIREFRAME to true to load /WIRE/ instead of /UI/.
 *   4. Replace readSensor() with real sensor values (permittivity, viscosity, temp).
 */

//remove "/* */" and run it in arduino
/*
#include <SPI.h>
#include <SD.h>
#include <TFT_eSPI.h>

TFT_eSPI tft = TFT_eSPI();

#define SD_CS_PIN        5          // Adjust to your microSD CS pin
#define USE_WIREFRAME    false      // true -> /WIRE/*.BMP, false -> /UI/*.BMP
#define READ_DURATION_MS 30000UL    // 30 seconds per parameter

// Exact UI palette (RGB565)
#define COL_BG      0xF7BE  // #F1F5F9
#define COL_WHITE   0xFFFF  // #FFFFFF
#define COL_INK     0x08E5  // #0F172A
#define COL_MUTED   0x63B1  // #64748B
#define COL_ACCENT  0x0354  // #0369A1

const char* ASSET_DIR = USE_WIREFRAME ? "/WIRE" : "/UI";

enum ScreenState { ST_HOME, ST_OILMENU, ST_READING, ST_DONE_ONE, ST_DONE_ALL };
enum ParamKind   { P_PRM = 0, P_VIS = 1, P_TMP = 2 };

ScreenState state = ST_HOME;
ParamKind currentParam = P_PRM;
bool sequenceMode = false;
int  seqIndex = 0;  // 0=PRM, 1=VIS, 2=TMP
unsigned long readStartMs = 0;
unsigned long lastUiUpdateMs = 0;

float lastVal[3] = { 0.0f, 0.0f, 0.0f };

bool inRect(uint16_t tx, uint16_t ty, int x, int y, int w, int h) {
  return (tx >= x && tx < (x + w) && ty >= y && ty < (y + h));
}

uint16_t read16(File &f) {
  uint16_t res;
  ((uint8_t *)&res)[0] = f.read();
  ((uint8_t *)&res)[1] = f.read();
  return res;
}
uint32_t read32(File &f) {
  uint32_t res;
  ((uint8_t *)&res)[0] = f.read();
  ((uint8_t *)&res)[1] = f.read();
  ((uint8_t *)&res)[2] = f.read();
  ((uint8_t *)&res)[3] = f.read();
  return res;
}

bool drawBmp(const char *filename, int16_t x, int16_t y) {
  File bmpFile = SD.open(filename, FILE_READ);
  if (!bmpFile) { Serial.printf("Missing BMP: %s\n", filename); return false; }
  if (read16(bmpFile) != 0x4D42) { bmpFile.close(); return false; }
  read32(bmpFile); read32(bmpFile);
  uint32_t imageOffset = read32(bmpFile);
  read32(bmpFile);
  int32_t w = (int32_t)read32(bmpFile);
  int32_t h = (int32_t)read32(bmpFile);
  if (read16(bmpFile) != 1 || read16(bmpFile) != 24 || read32(bmpFile) != 0) {
    bmpFile.close(); return false;
  }
  bool flip = (h > 0);
  if (h < 0) h = -h;
  uint32_t rowSize = (w * 3 + 3) & ~3;
  uint8_t  lineBuf[w * 3];
  uint16_t row565[w];

  tft.startWrite();
  for (int32_t row = 0; row < h; row++) {
    uint32_t pos = imageOffset + (flip ? (h - 1 - row) : row) * rowSize;
    bmpFile.seek(pos);
    bmpFile.read(lineBuf, w * 3);
    for (int32_t col = 0; col < w; col++) {
      uint8_t b = lineBuf[col * 3 + 0];
      uint8_t g = lineBuf[col * 3 + 1];
      uint8_t r = lineBuf[col * 3 + 2];
      row565[col] = tft.color565(r, g, b);
    }
    tft.pushImage(x, y + row, w, 1, row565);
  }
  tft.endWrite();
  bmpFile.close();
  return true;
}

bool drawRaw565(const char *filename, int16_t x, int16_t y, int16_t w, int16_t h) {
  File f = SD.open(filename, FILE_READ);
  if (!f) return false;
  uint16_t rowBuf[w];
  tft.startWrite();
  for (int16_t row = 0; row < h; row++) {
    f.read((uint8_t *)rowBuf, w * 2);
    tft.pushImage(x, y + row, w, 1, rowBuf);
  }
  tft.endWrite();
  f.close();
  return true;
}

void showAsset(const char *baseName) {
  char path[40];
  snprintf(path, sizeof(path), "%s/%s.BMP", ASSET_DIR, baseName);
  drawBmp(path, 0, 0);
}

// Replace with real sensor reads (no diagnostic verdicts yet)
float readSensor(ParamKind p) {
  float t = millis() * 0.001f;
  if (p == P_PRM) return 2.22f + 0.03f * sinf(t);
  if (p == P_VIS) return 14.2f + 0.25f * cosf(t);
  return 28.5f + 0.2f * sinf(t * 0.5f);
}

void goHome()    { state = ST_HOME;    showAsset("HOME"); }
void goOilMenu() { state = ST_OILMENU; showAsset("OILMENU"); }

void startRead(ParamKind p, bool isSeq, int sIdx) {
  state = ST_READING;
  currentParam = p;
  sequenceMode = isSeq;
  seqIndex = sIdx;
  readStartMs = millis();
  lastUiUpdateMs = 0;
  if (isSeq) {
    const char* seqFiles[3] = { "SEQ_1", "SEQ_2", "SEQ_3" };
    showAsset(seqFiles[sIdx]);
  } else {
    const char* sngFiles[3] = { "READ_PRM", "READ_VIS", "READ_TMP" };
    showAsset(sngFiles[(int)p]);
  }
}

void finishRead() {
  if (sequenceMode && seqIndex < 2) {
    startRead((ParamKind)(seqIndex + 1), true, seqIndex + 1);
    return;
  }
  if (sequenceMode) {
    state = ST_DONE_ALL;
    showAsset("DONE_ALL");
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(COL_INK, COL_WHITE);
    char buf[16];
    snprintf(buf, sizeof(buf), "%.2f", lastVal[P_PRM]); tft.drawString(buf, 86,  140, 4);
    snprintf(buf, sizeof(buf), "%.1f", lastVal[P_VIS]); tft.drawString(buf, 240, 140, 4);
    snprintf(buf, sizeof(buf), "%.1f", lastVal[P_TMP]); tft.drawString(buf, 394, 140, 4);
  } else {
    state = ST_DONE_ONE;
    const char* dFiles[3] = { "DONE_PRM", "DONE_VIS", "DONE_TMP" };
    showAsset(dFiles[(int)currentParam]);
    char buf[16];
    if (currentParam == P_PRM) snprintf(buf, sizeof(buf), "%.2f", lastVal[P_PRM]);
    else                       snprintf(buf, sizeof(buf), "%.1f", lastVal[(int)currentParam]);
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(COL_INK, COL_WHITE);
    tft.drawString(buf, 356, 145, 7);
  }
}

void updateReadingUI() {
  unsigned long elapsed = millis() - readStartMs;
  if (elapsed >= READ_DURATION_MS) { finishRead(); return; }
  if (millis() - lastUiUpdateMs < 250) return;
  lastUiUpdateMs = millis();

  float val = readSensor(currentParam);
  lastVal[(int)currentParam] = val;

  char vbuf[16];
  if (currentParam == P_PRM) snprintf(vbuf, sizeof(vbuf), "%.2f", val);
  else                       snprintf(vbuf, sizeof(vbuf), "%.1f", val);
  tft.fillRect(38, 114, 324, 72, COL_WHITE);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(COL_INK, COL_WHITE);
  tft.drawString(vbuf, 356, 150, 7);

  int remSec = (int)((READ_DURATION_MS - elapsed + 999) / 1000);
  char tbuf[12];
  snprintf(tbuf, sizeof(tbuf), "%02ds", remSec);
  uint16_t tbg = USE_WIREFRAME ? COL_WHITE : COL_BG;
  tft.fillRect(360, 224, 100, 26, tbg);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(COL_ACCENT, tbg);
  tft.drawString(tbuf, 456, 237, 4);

  int pw = (int)((elapsed * 436UL) / READ_DURATION_MS);
  if (pw > 436) pw = 436;
  tft.fillRect(22, 258, pw, 18, COL_ACCENT);

  char sbuf[24];
  snprintf(sbuf, sizeof(sbuf), "Sample %lu / 30", (elapsed / 1000UL) + 1);
  tft.fillRect(300, 189, 144, 18, COL_WHITE);
  tft.setTextDatum(MR_DATUM);
  tft.setTextColor(COL_MUTED, COL_WHITE);
  tft.drawString(sbuf, 444, 198, 2);
}

void handleTouch(uint16_t tx, uint16_t ty) {
  switch (state) {
    case ST_HOME:
      if (inRect(tx, ty, 16, 66, 140, 204)) goOilMenu();
      // Vibration (170,66,140,204) & Pollution (324,66,140,204) intentionally disabled!
      break;
    case ST_OILMENU:
      if (inRect(tx, ty, 12, 8, 92, 34))          goHome();
      else if (inRect(tx, ty, 16, 66, 216, 110))  startRead(P_PRM, false, 0);
      else if (inRect(tx, ty, 248, 66, 216, 110)) startRead(P_VIS, false, 0);
      else if (inRect(tx, ty, 16, 190, 216, 110)) startRead(P_TMP, false, 0);
      else if (inRect(tx, ty, 248, 190, 216, 110)) startRead(P_PRM, true, 0);
      break;
    case ST_READING:
      if (inRect(tx, ty, 12, 8, 100, 34)) goOilMenu();
      break;
    case ST_DONE_ONE:
      if (inRect(tx, ty, 20, 238, 212, 58))  startRead(currentParam, false, 0);
      else if (inRect(tx, ty, 248, 238, 212, 58)) goHome();
      break;
    case ST_DONE_ALL:
      if (inRect(tx, ty, 20, 238, 212, 58))  startRead(P_PRM, true, 0);
      else if (inRect(tx, ty, 248, 238, 212, 58)) goHome();
      break;
  }
}

void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(1);
  tft.setSwapBytes(false);
  if (!SD.begin(SD_CS_PIN)) {
    tft.fillScreen(COL_WHITE);
    tft.setTextColor(COL_INK, COL_WHITE);
    tft.drawString("SD CARD INIT FAILED", 20, 20, 4);
    while (1) delay(100);
  }
  goHome();
}

void loop() {
  if (state == ST_READING) updateReadingUI();
  uint16_t tx = 0, ty = 0;
  if (tft.getTouch(&tx, &ty)) {
    handleTouch(tx, ty);
    delay(220);
  }
}
*/