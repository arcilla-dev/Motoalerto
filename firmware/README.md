### Build Instructions

The `build/` directory is excluded from version control because it contains generated build artifacts.

After cloning the repository, configure and build the project using ESP-IDF:

```bash
idf.py set-target esp32s3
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
- ESP-IDF v6.1
- CMake and Ninja (provided through the ESP-IDF environment)
- ESP32-S3 development board