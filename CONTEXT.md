# MOTOALERTO — ESP-IDF Firmware Context

## Environment & Project Layout
- **Target:** Classic `esp32` (4 MB flash)
- **Framework:** **ESP-IDF v6.1** (`C:/esp/v6.1/esp-idf`)
  - Use modern drivers only (`driver/i2c_master.h`, `driver/spi_master.h`), NOT legacy `driver/i2c.h`.
- **ESP-IDF project root:** `Motoalerto/firmware/` (not repo root; run `idf.py` from `firmware/`).
  - `.vscode/c_cpp_properties.json`: `${workspaceFolder}/firmware/build/compile_commands.json` (change to `${workspaceFolder}/build/compile_commands.json` if opening `firmware/` directly).
- **Verified folder structure:**
  - `firmware/main/Motoalerto.c`
  - `firmware/main/CMakeLists.txt` — uses `INCLUDE_DIRS "."` and **`PRIV_REQUIRES ili9488 fdc2214 max31855`**
  - `firmware/components/ili9488/` — `ili9488.c`, `include/ili9488.h`, `CMakeLists.txt` (`REQUIRES esp_driver_gpio esp_driver_spi`)
  - `firmware/components/fdc2214/` — `fdc2214.c`, `include/fdc2214.h`, `CMakeLists.txt` (`REQUIRES esp_driver_i2c esp_driver_gpio`, `PRIV_REQUIRES log freertos`)
  - `firmware/components/max31855/` — `max31855.c`, `include/max31855.h`, `CMakeLists.txt` (registered in `main/CMakeLists.txt`; draft uses `REQUIRES esp_driver_spi esp_driver_gpio`, `PRIV_REQUIRES log freertos`)

## Active Bus & Pin Map (No Conflicts)
| Peripheral | Bus / Settings | Pins (ESP32 GPIO) | Notes |
|---|---|---|---|
| **ILI9488 TFT** | `SPI3_HOST` (VSPI), 27 MHz | `CS=5`, `DC=16`, `RST=17`, `LED=25`, `SCK=18`, `MISO=19`, `MOSI=23` | `TFT_LED` moved off `GPIO 22` (conflicted with `FDC_SCL`). `ili9488_init()` owns `SPI3_HOST`. |
| **FDC2214** | `I2C_NUM_0`, 400 kHz, addr `0x2A` (`ADDR=GND`) | `SDA=21`, `SCL=22` | `f_ref_hz=40e6` (ext osc; `~43e6` if internal), `l_henry=18e-6`. |
| **MAX31855** (K-type) | `SPI2_HOST` (HSPI), 1 MHz, Mode 0 | `CLK=13`, `CS=27`, `DO(MISO)=26` | Read-only (`mosi_io_num = -1`). `max31855_init()` owns `SPI2_HOST`. |

## Existing Driver Public APIs
- **`ili9488.h`** (currently **portrait: `ILI9488_WIDTH 320`, `ILI9488_HEIGHT 480`**):
  - `ili9488_config_t`: `host, sck, mosi, miso, cs, dc, rst, backlight, clock_hz` (no `shared_bus` or DMA field)
  - `ili9488_init(const ili9488_config_t *config)`
  - `ili9488_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)`
  - `ili9488_write_pixels(const uint16_t *colors, size_t count)`
  - `ili9488_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)`
  - `ili9488_draw_image565(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint8_t *img)` — expects 16-bit true color, horizontal scan, **low byte first (RGB565 LE)**
- **`fdc2214.h`** (`FDC2214_ADDR_LOW=0x2A`, `FDC2214_ADDR_HIGH=0x2B`, `MFG_ID=0x5449`, `DEV_ID=0x3055`):
  - `fdc2214_config_t`: `port, sda, scl, addr, clock_hz, f_ref_hz, l_henry, use_ext_osc`
  - `fdc2214_reading_t`: `raw, err_flags, freq_hz, cap_pf`
  - `fdc2214_init(const fdc2214_config_t *config)` / `fdc2214_read_ch0(fdc2214_reading_t *out)`
- **`max31855.h`** (draft; `MAX31855_FAULT_OPEN=0x01`, `SHORT_GND=0x02`, `SHORT_VCC=0x04`):
  - `max31855_config_t`: `host, sclk, cs, miso, clock_hz`
  - `max31855_reading_t`: `temp_c, internal_c, fault, has_fault, raw`
  - `max31855_init(const max31855_config_t *config)` / `max31855_read(max31855_reading_t *out)`

## Rules to Avoid Random Conflicts
1. **Reserved GPIOs (wired):** `5, 13, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27`.
2. **Avoid / caution GPIOs:**
   - Flash `6–11`: never use.
   - Strapping `0, 2, 12, 15`: avoid for new peripherals.
   - Input-only `34, 35, 36, 39`: analog/interrupt inputs only (cannot be CS/CLK/MOSI).
   - If Wi-Fi is ever enabled, put analog sensors on **ADC1 (`GPIO 32–39`)**, not ADC2.
3. **SPI bus sharing (`SPI2_HOST` and `SPI3_HOST`):**
   - `ili9488_init()` owns `SPI3_HOST` and `max31855_init()` owns `SPI2_HOST` (`mosi_io_num = -1`).
   - Before adding another device to either bus (SD card, touch controller, `IIS3DWB`, `ADS8860`), refactor `spi_bus_initialize()` out to `app_main()`, set a valid `mosi_io_num` on `SPI2_HOST` if needed, assign separate CS pins, and pull unused CS pins HIGH before init.
4. **Old-note conflict warning (`IIS3DWB`):** Older standalone notes suggested `CS=5, SCK=18, MOSI=23, MISO=19` — those collide with the **ILI9488 TFT**. Wire `IIS3DWB` on `SPI2_HOST` (shared, with a free CS pin) instead.
5. **Display vs. SD asset pack orientation:** `ili9488.h` is **320×480 (portrait)**, while the SD asset pack (`UI/*.BMP`, `WIRE/*.BMP`, `RGB565/*.BIN` 307,200 B) is **480×320 (landscape)**. Flip `MADCTL` in `ili9488.c` and swap `ILI9488_WIDTH`/`HEIGHT` before loading those assets. `RGB565/*.BIN` byte order (RGB565 LE) already matches `ili9488_draw_image565()`.
6. **Component & CMake conventions:**
   - Keep each driver isolated in `firmware/components/<name>/` with `include/<name>.h`, `<name>.c`, and `CMakeLists.txt` (`INCLUDE_DIRS "include"`). Do NOT merge `include/` folders or cross-`#include` drivers; combine them only in `main/Motoalerto.c`.
   - Headers `#include`d in `<name>.h` go under `REQUIRES`; `.c`-only deps go under `PRIV_REQUIRES`.
   - Add every new component to **`PRIV_REQUIRES`** in `firmware/main/CMakeLists.txt`.
   - After adding a new component folder, run `idf.py reconfigure` before `idf.py build`.
   - Pass pins via `<name>_config_t` from `Motoalerto.c`; mark driver-internal handles, helpers, and `TAG` as `static`.

## Still Unconfirmed (Ask Before Coding)
- **Oil temp hardware:** `MAX31855` (K-type thermocouple, current code) vs. `MAX31865` (PT100/PT1000 RTD, in older research notes) — not interchangeable.
- **UI input:** 4 physical buttons vs. touchscreen (asset pack uses 480×320 daylight light UI, FAT32 8.3 filenames, no Wi-Fi/battery/clock/history/Pass-Fail verdict banners).
- **SD card CS pin** is not assigned yet; `ili9488.c` internals (DMA channel, `MADCTL`, `spi_bus_initialize`) should be shared when adding SD or landscape UI.
- **Not yet integrated:** `IIS3DWB`, `ADS8860`/piezo paddle, float switch, and exhaust gas sensors.