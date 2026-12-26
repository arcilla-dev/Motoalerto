#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_err.h"

#define FDC2214_ADDR_LOW    0x2A    /* ADDR pin tied to GND */
#define FDC2214_ADDR_HIGH   0x2B    /* ADDR pin tied to 3V3 */

#define FDC2214_MFG_ID      0x5449
#define FDC2214_DEV_ID      0x3055

typedef struct {
    i2c_port_num_t port;    /* e.g., I2C_NUM_0 */
    gpio_num_t sda;         /* e.g., GPIO_NUM_21 */
    gpio_num_t scl;         /* e.g., GPIO_NUM_22 */
    uint8_t addr;           /* FDC2214_ADDR_LOW (0x2A) or FDC2214_ADDR_HIGH (0x2B) */
    uint32_t clock_hz;      /* I2C bus clock, e.g., 400000 */
    double f_ref_hz;        /* 40e6 for ext. oscillator; ~43e6 for internal */
    double l_henry;         /* Tank inductance, e.g., 18e-6 */
    bool use_ext_osc;       /* true = 0x1E01 (ext. 40 MHz), false = 0x1C01 (internal) */
} fdc2214_config_t;

typedef struct {
    uint32_t raw;           /* 28-bit conversion result */
    uint8_t err_flags;      /* Top 4 bits of DATA_CH0 (watchdog / amplitude flags) */
    double freq_hz;         /* Calculated sensor oscillation frequency (Hz) */
    double cap_pf;          /* Total tank + probe capacitance (pF); 0 if raw == 0 */
} fdc2214_reading_t;

/* Set up I2C, reset the FDC2214, verify ID, and configure CH0. Call once. */
esp_err_t fdc2214_init(const fdc2214_config_t *config);

/* Read CH0 raw code, error flags, sensor frequency, and total capacitance. */
esp_err_t fdc2214_read_ch0(fdc2214_reading_t *out);