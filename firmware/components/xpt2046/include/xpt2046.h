#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

typedef struct {
    uint16_t x_min;      /* Raw 12-bit value at left edge (after optional swap_xy) */
    uint16_t x_max;      /* Raw 12-bit value at right edge */
    uint16_t y_min;      /* Raw 12-bit value at top edge */
    uint16_t y_max;      /* Raw 12-bit value at bottom edge */
    bool swap_xy;        /* true when touch X/Y axes are rotated 90 deg vs. landscape */
    bool invert_x;
    bool invert_y;
} xpt2046_cal_t;

typedef struct {
    spi_host_device_t host;  /* Bus must already be initialized via spi_bus_initialize() */
    gpio_num_t cs;
    gpio_num_t irq;          /* T_IRQ (active LOW); GPIO_NUM_NC to poll pressure over SPI */
    int clock_hz;            /* Up to 2500000 Hz; 2000000 Hz recommended */
    uint16_t width;          /* Screen width in pixels (480 for landscape) */
    uint16_t height;         /* Screen height in pixels (320 for landscape) */
    uint16_t z_threshold;    /* Minimum pressure delta (e.g., 400) */
    xpt2046_cal_t cal;
} xpt2046_config_t;

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t raw_x;
    uint16_t raw_y;
    int32_t z;
} xpt2046_point_t;

/* Attach XPT2046 to an initialized SPI bus. Call once. */
esp_err_t xpt2046_init(const xpt2046_config_t *config);

/* Returns true if screen is currently touched and fills *out; false otherwise. */
bool xpt2046_read(xpt2046_point_t *out);