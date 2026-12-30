MOTOALERTO - 480x320 Touchscreen TFT SD Card Asset Pack
=========================================================

WHAT IS INSIDE
--------------
1. SD_CARD_ROOT/   <-- Copy the CONTENTS inside this folder straight to the root of your FAT32 microSD card.
   - UI/           12 full-screen Daylight Clean UI backgrounds (480x320, 24-bit uncompressed BMP)
   - WIRE/         12 full-screen Blueprint Wireframe backgrounds (same exact hitboxes & zones)
   - ICONS/        11 standalone icon sprites (24-bit uncompressed BMP, matched solid backgrounds)
   - RGB565/       12 optional fast-load raw 16-bit little-endian RGB565 .BIN files (307,200 bytes each)

2. PREVIEW/        <-- Reference PNGs only (do NOT copy to SD card)
   - CONTACT_UI.png     All 12 daylight UI screens
   - CONTACT_WIRE.png   All 12 wireframe screens
   - MOCK_FLOW.png      4-step walkthrough with simulated values drawn into the live slots
   - TOUCH_MAP.png      Exact pixel coordinates (x, y, w, h) for touch buttons & dynamic zones

3. LAYOUT.csv      Exact touch hitboxes & dynamic text/bar rectangle coordinates
4. ASSETS.csv      Full manifest of every asset file, dimensions, format, and byte size
5. TFT_DEMO.ino    Ready-to-adapt ESP32 / Arduino sketch (TFT_eSPI + SD + 30s state machine)

DESIGN RULES APPLIED
--------------------
- Resolution: 480 x 320 landscape (3.5" ILI9488 / ILI9486 / ST7796S class TFTs).
- Filenames: Strictly FAT32 8.3 safe (<= 8 chars + .BMP/.BIN) so both Arduino SD.h and SdFat read them.
- Theme: Daylight-readable light background (#F1F5F9 / #FFFFFF), dark slate text (#0F172A), steel-blue active accent (#0369A1).
- Excluded: No Wi-Fi, battery, clock, history/past readings, or diagnostic Pass/Fail/Warning verdicts.
- Disabled buttons: Vibration and Pollution on HOME.BMP are greyed out and intentionally no-op in TFT_DEMO.ino.
- Reading duration: 30 seconds per parameter (or 3 x 30s in Read All sequence: Perm -> Visc -> Temp).
- Shared coordinates: All 6 live reading screens (READ_* and SEQ_*) share IDENTICAL live-value, timer, and progress-bar boxes.

QUICK NOTES
-----------
- SD card formatting: Use FAT32 (cards <= 32 GB work best with Arduino SD.h).
- Color order: If reds and blues look swapped on your specific TFT driver with drawRaw565(), toggle tft.setSwapBytes(true).
  The drawBmp() function calls tft.color565(r, g, b) directly and works regardless of byte order.
- Viscosity unit: Assets currently display "cP" (dynamic viscosity). If your prototype reads kinematic viscosity (cSt)
  or relative damping ratio, edit the label string in your firmware overlay or regenerate the BMPs.
- Touch calibration: Run TFT_eSPI's Touch_calibrate example first so tft.getTouch() maps cleanly to 0..479 x 0..319.
- Faster BMP redraws: If 24-bit BMP reads feel slightly slow over shared SPI, switch to /RGB565/*.BIN using drawRaw565()
  and increase SPI clock in User_Setup.h (e.g., SPI_READ_FREQUENCY 20000000 or 27000000).
- SPI sharing tip: Make sure TFT CS and SD CS are separate GPIOs and pull unused CS pins HIGH before init if wiring hangs.
