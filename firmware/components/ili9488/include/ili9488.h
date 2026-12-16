#pragma once

#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_err.h"

#define ILI9488_WIDTH  320
#define ILI9488_HEIGHT 480

typedef struct {
    spi_host_device_t host;
    gpio_num_t sck;
    gpio_num_t mosi;
    gpio_num_t miso;
    gpio_num_t cs;
    gpio_num_t dc;
    gpio_num_t rst;
    gpio_num_t backlight;
    int clock_hz;
} ili9488_config_t;

/* Set up GPIO and SPI, reset the panel, send the init sequence. Call once. */
esp_err_t ili9488_init(const ili9488_config_t *config);

/* Select the rectangle (inclusive corners) that the next pixels go into. */
esp_err_t ili9488_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

/* Stream RGB565 pixels into the current window. */
esp_err_t ili9488_write_pixels(const uint16_t *colors, size_t count);

esp_err_t ili9488_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            uint16_t color);

/* Image2Lcd output: 16-bit true colour, horizontal scan, low byte first. */
esp_err_t ili9488_draw_image565(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                const uint8_t *img);
