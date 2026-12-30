idf_component_register(
    SRCS "Motoalerto.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        ili9488
        xpt2046
        fdc2214
        max31855
        fatfs
        sdmmc
        esp_driver_sdspi
        esp_driver_spi
        esp_driver_gpio
        log
        freertos
)