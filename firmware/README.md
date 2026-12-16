### Build Instructions

The `build/` directory is excluded from version control because it contains generated build artifacts.

After cloning the repository, configure and build the project using ESP-IDF:

```bash
idf.py set-target esp32
idf.py build
```

ESP-IDF will automatically generate the `build/` directory and its required contents.

To flash the firmware:

```bash
idf.py flash
```

To monitor serial output:

```bash
idf.py monitor
```

**Prerequisites:**
- [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32/get-started/index.html) (includes the toolchain, CMake and Ninja)
- ESP32 development board
- 3.5" 320x480 ILI9488 SPI display
- USB data cable

For wiring, see the schematics in [`hardware/`](hardware/).