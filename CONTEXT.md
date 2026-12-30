# MOTOALERTO — ESP-IDF Firmware Context

## Environment & Project Layout
- **Target:** Classic `esp32` (`--flash-size 4MB` / `4,194,304` bytes)
- **Framework:** **ESP-IDF v6.1** (`C:/esp/v6.1/esp-idf`)
  - Use modern drivers only (`driver/i2c_master.h`, `driver/spi_master.h`), NOT legacy `driver/i2c.h`.
- **ESP-IDF project root:** `Motoalerto/firmware/` (not repo root; run `idf.py` commands from `firmware/`).
- **VS Code setup (keep a single `.vscode/` at repo root `Motoalerto/`):**
  - `.vscode/c_cpp_properties.json`: `"compileCommands": "${workspaceFolder}/firmware/build/compile_commands.json"` (drop `/firmware` only if opening `firmware/` directly).
  - `.vscode/settings.json`: `"idf.projectPath": "${workspaceFolder}/firmware"`. Optional custom PowerShell terminal profile launching `C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1` with `"cwd": "${workspaceFolder}/firmware"` avoids the "no build configurations exist" prompt when opening the terminal from root.
  - Keep paths portable (`${workspaceFolder}` only — do NOT commit a hardcoded `compilerPath`). Track `.vscode/c_cpp_properties.json` via `.gitignore` exceptions (`.vscode/*` + `!.vscode/c_cpp_properties.json`). Never commit `firmware/build/` or `compile_commands.json`.
- **Verified folder structure:**
  - `firmware/main/Motoalerto.c`
  - `firmware/main/CMakeLists.txt` — `INCLUDE_DIRS "."` and **`PRIV_REQUIRES ili9488 fdc2214 max31855`** (NOT `REQUIRES`)
  - `firmware/components/ili9488/` — `ili9488.c`, `include/ili9488.h`, `CMakeLists.txt` (`REQUIRES esp_driver_gpio esp_driver_spi`)
  - `firmware/components/fdc2214/` — `fdc2214.c`, `include/fdc2214.h`, `CMakeLists.txt` (`REQUIRES esp_driver_i2c esp_driver_gpio`, `PRIV_REQUIRES log freertos`)
  - `firmware/components/max31855/` — `max31855.c`, `include/max31855.h`, `CMakeLists.txt` (draft registered in `main/CMakeLists.txt`; uses `REQUIRES esp_driver_spi esp_driver_gpio`, `PRIV_REQUIRES log freertos` — confirm saved files)
  - `firmware/assets/` — backup/reference copy of `motoalerto_tft_sd_assets` (`SD_CARD_ROOT/`, `PREVIEW/`, `ASSETS.csv`, `LAYOUT.csv`, `README.txt`, `TFT_DEMO.ino`)

## Active Bus & Pin Map (No Conflicts)
| Peripheral | Bus / Settings | Pins (ESP32 GPIO) | Notes |
|---|---|---|---|
| **ILI9488 TFT** | `SPI3_HOST` (VSPI), 27 MHz | `CS=5`, `DC=16`, `RST=17`, `LED=25`, `SCK=18`, `MISO=19`, `MOSI=23` | `TFT_LED` moved off `GPIO 22` (conflicted with `FDC_SCL`). `ili9488_init()` owns `SPI3_HOST`. |
| **FDC2214** | `I2C_NUM_0`, 400 kHz, addr `0x2A` (`ADDR=GND`; `0x2B` if `ADDR=3V3`) | `SDA=21`, `SCL=22` | `f_ref_hz=40e6` (ext osc; `~43e6` if internal), `l_henry=18e-6`. `fdc2214_init()` owns `I2C_NUM_0`. |
| **MAX31855** (K-type) | `SPI2_HOST` (HSPI), 1 MHz (up to 5 MHz), Mode 0 | `CLK=13`, `CS=27`, `DO(MISO)=26` | Read-only (`mosi_io_num = -1`). `max31855_init()` owns `SPI2_HOST`. |

## Existing Driver Public APIs & Verified Internals
- **`ili9488.h` / `ili9488.c`** (currently **portrait: `ILI9488_WIDTH 320`, `ILI9488_HEIGHT 480`**):
  - API: `ili9488_config_t` (`host, sck, mosi, miso, cs, dc, rst, backlight, clock_hz` — no `shared_bus`/DMA field), `ili9488_init()`, `ili9488_set_window()`, `ili9488_write_pixels()`, `ili9488_fill_rect()`, `ili9488_draw_image565()`.
  - Verified internals: No hardcoded pins; `DMA_ATTR` 1-row buffer (`ILI9488_WIDTH * 3` B — 960 B portrait, auto-scales to 1,440 B landscape), `SPI_DMA_CH_AUTO`, manual CS (`spics_io_num = -1`, `gpio_set_level`) + `spi_device_polling_transmit()`.
  - `init_cmds[]` sets `0x36` (`MADCTL`) = `0x48` (portrait, BGR) and `0x3A` = `0x66` (18-bit SPI).
  - `ili9488_draw_image565()` reads `img[0] | (img[1] << 8)` (little-endian RGB565) and converts via `rgb565_to_666()` — matches `/RGB565/*.BIN`.
- **`fdc2214.h` / `fdc2214.c`** (`FDC2214_ADDR_LOW=0x2A`, `ADDR_HIGH=0x2B`, `MFG_ID=0x5449`, `DEV_ID=0x3055`):
  - API: `fdc2214_config_t` (`port, sda, scl, addr, clock_hz, f_ref_hz, l_henry, use_ext_osc`), `fdc2214_reading_t` (`raw, err_flags, freq_hz, cap_pf`), `fdc2214_init()`, `fdc2214_read_ch0()`.
  - Verified internals: Owns `I2C_NUM_0` (`i2c_new_master_bus`, `enable_internal_pullup = true`, `glitch_ignore_cnt = 7`, calls `cleanup_i2c()` on re-init/error). `RCOUNT_CH0=0xFFFF`, `SETTLECOUNT_CH0=0x0400`, `CLOCK_DIV_CH0=0x1001` (`FIN_SEL=1`, `FREF_DIV=1` — ~26.6 ms/conv at 40 MHz), `DRIVE_CURR_CH0=0x8000`, `MUX_CONFIG=0x020D` (CH0 only, 10 MHz deglitch). Reads `REG_DATA_CH0` (MSW) before `REG_DATA_LSB_CH0` (LSW); guards `if (raw > 0)`.
- **`max31855.h`** (draft; `MAX31855_FAULT_OPEN=0x01`, `SHORT_GND=0x02`, `SHORT_VCC=0x04`):
  - API: `max31855_config_t` (`host, sclk, cs, miso, clock_hz`), `max31855_reading_t` (`temp_c, internal_c, fault, has_fault, raw`), `max31855_init()`, `max31855_read()`.

## Rules to Avoid Random Conflicts
1. **Reserved GPIOs (wired):** `5, 13, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27`.
2. **Avoid / caution GPIOs:**
   - Flash `6–11`: never use.
   - Strapping `0, 2, 12, 15`: avoid for new peripherals.
   - Input-only `34, 35, 36, 39`: analog/interrupt inputs only (cannot be CS/CLK/MOSI).
   - If Wi-Fi might be added later, put analog sensors on **ADC1 (`GPIO 32–39`)**, not ADC2.
3. **Bus ownership & sharing (`SPI2_HOST`, `SPI3_HOST`, `I2C_NUM_0`):**
   - `ili9488_init()` owns `SPI3_HOST`, `max31855_init()` owns `SPI2_HOST` (`mosi_io_num = -1`), and `fdc2214_init()` owns `I2C_NUM_0`.
   - Before adding another SPI device (SD card, touch controller, `IIS3DWB`, `ADS8860`), hoist `spi_bus_initialize()` out to `app_main()`, set a real `mosi_io_num` on `SPI2_HOST` if needed, assign separate CS pins, pull unused CS pins HIGH before init, and either hand CS to the SPI driver or wrap multi-device/task access with `spi_device_acquire_bus()`.
   - Before adding another I²C device on GPIOs 21/22, hoist `i2c_new_master_bus()` out to `app_main()`.
4. **Old-note conflict warning (`IIS3DWB`):** Older standalone notes suggested `CS=5, SCK=18, MOSI=23, MISO=19` — those collide with the **ILI9488 TFT**. Wire `IIS3DWB` on `SPI2_HOST` (shared, with a free CS pin) instead.
5. **Component & CMake conventions:**
   - Keep each driver isolated in `firmware/components/<name>/` with `include/<name>.h`, `<name>.c`, and `CMakeLists.txt` (`INCLUDE_DIRS "include"`). Do NOT merge `include/` folders or cross-`#include` drivers; combine them only in `main/Motoalerto.c` (keep `ili9488` hardware-only; move UI screens into `components/tft_ui/`).
   - Headers `#include`d in `<name>.h` go under `REQUIRES`; `.c`-only deps go under `PRIV_REQUIRES`.
   - Add every new component to **`PRIV_REQUIRES`** in `firmware/main/CMakeLists.txt` (or `main/` won't find its header).
   - After adding a new component folder, run `idf.py reconfigure` before `idf.py build` (and make sure Windows didn't append a hidden `.txt` extension to `CMakeLists.txt` or `.h` files).
   - Pass pins via `<name>_config_t` from `Motoalerto.c`; mark driver-internal handles, helpers, and `TAG` as `static`.

## Subtle Warnings & Gotchas
### Driver Internals & Build Hygiene
- **`ili9488.c` backlight boot flash:** `ili9488_init()` drives `config->backlight` HIGH *before* `init_cmds[]` and `fill_rect()` run, which can briefly flash random GRAM on boot. Move `gpio_set_level(config->backlight, 1)` to after clearing the screen.
- **`ili9488.c` negative bit-shift:** If backlight is ever wired straight to `3V3` and `-1` is passed in `config->backlight`, guard `(1ULL << config->backlight)` so it doesn't shift by a negative count.
- **`ili9488/CMakeLists.txt` transitive dependency gap:** `ili9488.c` `#include`s `esp_check.h`, `freertos/FreeRTOS.h`, and `freertos/task.h`, but `CMakeLists.txt` only declares `REQUIRES esp_driver_gpio esp_driver_spi`. Add `PRIV_REQUIRES log freertos` to avoid relying on transitive dependencies.
- **`fdc2214.c` `FIN_SEL = 1` frequency cap:** Paired with `f_ref_hz = 40e6`, `FIN_SEL = 1` is valid up to ~**8.75 MHz** sensor frequency. Only change `REG_CLOCK_DIV_CH0` if the probe + tank coil ever oscillates faster than that.
- **Portrait vs. landscape orientation + BGR bit:** `ili9488.h` is **320×480 portrait** (`MADCTL 0x36 = 0x48`, BGR), while the asset pack is **480×320 landscape**. Change `0x48` → `0x28` (or `0xE8` rotated 180°) and swap `ILI9488_WIDTH`/`HEIGHT` before loading assets (row buffer auto-scales `960 B → 1,440 B`). Drop bit `0x08` if red and blue appear swapped.
- **Check for stray duplicates in `main/`:** `ili9488` is already a component at `firmware/components/ili9488/`. Confirm no duplicate `ili9488.c`/`.h` sit inside `firmware/main/` when splitting UI code (`draw_smiley`, future screens) into `components/tft_ui/`.
- **Harmless ESP-IDF v6.1 build noise:** Kconfig notes (`BT_NIMBLE_MESH_PROVISIONER`, `BTDM_CTRL_LEGACY_AUTH_VENDOR_EVT_EFF`, `FATFS_PRINT_*` `'default 0'`) and `esp_wifi` ↔ `wpa_supplicant` private-include `CMake Warning`s are built-in v6.1 noise — safe to ignore if `Project build complete.` appears.
- **VS Code red squiggles returning:** Expected temporarily after a fresh clone or `idf.py fullclean` (run `idf.py build` once to regenerate `compile_commands.json`), or if VS Code opens the wrong folder level (`Motoalerto/` vs `firmware/`). Run `Developer: Reload Window` after editing `.vscode/`.

### Assets, Flash & Git
- **Do NOT embed full UI screens in 4 MB flash:** Total flash is 4 MiB (`4,194,304` B). The uncompressed `motoalerto_tft_sd_assets` pack is **14.77 MiB** (55 files), and even the 12 `RGB565/*.BIN` screens alone take **3.52 MiB** (`3,686,400` B; `307,200` B each), leaving too little space for bootloader, partition table, and firmware. Keep `SD_CARD_ROOT/` contents on a **FAT32 microSD card (≤ 32 GB)** and treat `firmware/assets/` as reference/backup only. (The 11 `ICONS/*.BMP` files total only **62.39 KiB** and can be embedded later via `EMBED_FILES` or C arrays if desired.)
- **Folder placement:** Never put `assets/` inside `.vscode/`. ESP-IDF safely ignores `firmware/assets/` — if converting icons into `.c`/`.h` arrays to compile, place them in `firmware/main/` or `firmware/components/assets/` (with `CMakeLists.txt` + added to `PRIV_REQUIRES`), NOT `firmware/assets/`.
- **SD card / asset pack quirks:** Do **not** copy `PREVIEW/` PNGs onto the SD card; keep filenames strictly FAT32 8.3-safe; assets currently display `"cP"` (dynamic viscosity) — change the overlay label if reading kinematic viscosity (`cSt`) or damping ratio; Vibration & Pollution buttons on `HOME.BMP` are greyed out and intentionally no-op.
- **Git size note:** `UI/*.BMP` (5.27 MiB) and `WIRE/*.BMP` (5.27 MiB) are uncompressed bitmaps (well under GitHub's 100 MB per-file limit, safe to commit if teammates need them on clone).

### Upcoming Hardware / Analog Sensor Pitfalls
- **`MAX31855` vs. `MAX31865`:** Not interchangeable. `MAX31855` is K-type thermocouple only (read-only SPI, ~±2 °C typical accuracy — note even 1 °C shifts cold-oil viscosity by ~3–5%); `MAX31865` is PT100/PT1000 RTD (in older notes). Use an **ungrounded** stainless-sheathed or PTFE-insulated K-type probe (avoid fiberglass-braided probes — they wick oil).
- **Piezo paddle / `OPA2134` / `TL072` rail trap:** Neither `TL072` nor `OPA2134` is rail-to-rail — running on `0–5 V` fails within ~1.5–2 V of GND. Power from a regulated `9 V` or `12 V` rail with a buffered `VCC/2` virtual ground (`VGND`).
- **`ADS8860` vs. `ADS1115` & reference drift:** `ADS1115` (I²C, max 860 SPS) is too slow for ~kHz piezo ring-down capture. `ADS8860` (SPI, 1 MSPS) has **no internal reference** — requires an external reference (`REF5025`/`REF5030` + low-ESR `10 µF` + `100 nF`), ideally a separate low-noise 3.3 V LDO for `AVDD` and a 3.3 V rail-to-rail buffer + RC kickback filter. Do **not** feed a raw voltage divider from a draining 9 V battery into `ADS8860`; AC-couple into a `VREF/2` midpoint tied to the ADC reference.
- **Piezo brass-plate isolation & clamping:** Cured epoxy insulates the discs, so keep **Piezo 1 (driver)** brass plate on MCU `GND` and **Piezo 2 (receiver)** brass plate on **`VGND`** (do NOT tie them together). Use a `1 MΩ` bleed/bias resistor to `VGND` and small-signal Schottkys (`BAT54S`/`BAT85`), NOT power Schottkys (`1N5819`).

## Still Unconfirmed (Ask Before Coding)
- **TFT module silkscreen / controller:** Exact model name not yet noted (not blocking `ili9488.c`, needed when confirming SD slot / touch IC).
- **Oil temp hardware:** Final sign-off on `MAX31855` (K-type, current draft) vs. `MAX31865` (PT100/PT1000 RTD).
- **UI input:** 4 tactile buttons (`[UP]`, `[DOWN]`, `[SELECT]`, `[BACK]`) vs. touchscreen (`TOUCH_MAP.png` in asset pack).
- **SD card CS pin:** Not assigned yet (keep separate from `TFT_CS = GPIO 5`).
- **Current runtime status:** Smiley TFT screen, `FDC2214` CH0 every `200 ms`, `MAX31855` every `1000 ms` (initialized independently in `app_main()`). `IIS3DWB`, `ADS8860`/piezo paddle, float switch, and exhaust sensors are not integrated yet.