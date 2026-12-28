#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#define MAX31855_FAULT_OPEN       0x01
#define MAX31855_FAULT_SHORT_GND  0x02
#define MAX31855_FAULT_SHORT_VCC  0x04

typedef struct {
    spi_host_device_t host;  /* e.g., SPI2_HOST (HSPI on classic ESP32) */
    gpio_num_t sclk;         /* CLK pin, e.g., GPIO_NUM_13 */
    gpio_num_t cs;           /* CS pin, e.g., GPIO_NUM_27 */
    gpio_num_t miso;         /* DO pin, e.g., GPIO_NUM_26 */
    int clock_hz;            /* SPI clock, e.g., 1000000 (chip max is 5 MHz) */
} max31855_config_t;

typedef struct {
    double temp_c;           /* Thermocouple temp (C); NAN if fault or bus error */
    double internal_c;       /* Internal cold-junction temp (C); NAN if bus error */
    uint8_t fault;           /* Bitmask of MAX31855_FAULT_* (0 if OK or Wiring/Bus) */
    bool has_fault;          /* true if fault bit set or invalid SPI frame */
    uint32_t raw;            /* Full 32-bit SPI frame for debugging */
} max31855_reading_t;

/* Set up SPI, wait for power-up stabilization, and verify bus response. Call once. */
esp_err_t max31855_init(const max31855_config_t *config);

/* Read 32-bit frame and decode thermocouple temp, internal temp, and fault flags. */
esp_err_t max31855_read(max31855_reading_t *out);