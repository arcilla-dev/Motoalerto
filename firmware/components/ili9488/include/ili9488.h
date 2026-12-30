#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#define ILI9488_WIDTH           480
#define ILI9488_HEIGHT          320
#define ILI9488_BUF_ROWS        4
#define ILI9488_MAX_TRANSFER_SZ (ILI9488_WIDTH * ILI9488_BUF_ROWS * 3)

typedef struct {
    spi_host_device_t host;  /* Bus must already be initialized via spi_bus_initialize() */
    gpio_num_t cs;
    gpio_num_t dc;
    gpio_num_t rst;          /* Set GPIO_NUM_NC if tied high */
    gpio_num_t backlight;    /* Set GPIO_NUM_NC if tied to 3V3 */
    int clock_hz;
} ili9488_config_t;

/* Attach panel to an initialized SPI bus, reset it, and send the init sequence. Call once. */
esp_err_t ili9488_init(const ili9488_config_t *config);

/* Turn the backlight GPIO on or off (no-op if backlight == GPIO_NUM_NC). */
esp_err_t ili9488_set_backlight(bool on);

/* Select the rectangle (inclusive corners) that the next pixels go into. */
esp_err_t ili9488_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/* Stream RGB565 pixels into the current window. */
esp_err_t ili9488_write_pixels(const uint16_t *colors, size_t count);

esp_err_t ili9488_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            uint16_t color);

// Raw 16-bit RGB565 little-endian buffer, horizontal scan (matches /RGB565/*.BIN).
esp_err_t ili9488_draw_image565(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                const uint8_t *img);