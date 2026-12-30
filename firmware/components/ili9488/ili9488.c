#include "ili9488.h"

#include <stdbool.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BYTES_PER_PIXEL 3                                       /* 18-bit colour over SPI */
#define BUF_PIXELS      (ILI9488_WIDTH * ILI9488_BUF_ROWS)      /* 4 rows = 1920 pixels */
#define BUF_SIZE        (BUF_PIXELS * BYTES_PER_PIXEL)          /* 5760 bytes DMA buffer */

static const char *TAG = "ili9488";

static spi_device_handle_t s_spi;
static gpio_num_t s_dc = GPIO_NUM_NC;
static gpio_num_t s_backlight = GPIO_NUM_NC;
DMA_ATTR static uint8_t s_buf[BUF_SIZE];    /* DMA-capable transfer buffer */

/* Format: command, number of data bytes, data... ; 0x00 ends the list */
static const uint8_t init_cmds[] = {
    0xE0, 15, 0x00, 0x03, 0x09, 0x08, 0x16, 0x0A, 0x3F, 0x78, 0x4C, 0x09, 0x0A, 0x08, 0x16, 0x1A, 0x0F,
    0xE1, 15, 0x00, 0x16, 0x19, 0x03, 0x0F, 0x05, 0x32, 0x45, 0x46, 0x04, 0x0E, 0x0D, 0x35, 0x37, 0x0F,
    0xC0, 2, 0x17, 0x15,          /* power control 1 */
    0xC1, 1, 0x41,                /* power control 2 */
    0xC5, 3, 0x00, 0x12, 0x80,    /* VCOM */
    0x36, 1, 0x28,                /* landscape 480x320 BGR (0xE8 flip 180; 0x20/0xE0 if R/B swapped) */
    0x3A, 1, 0x66,                /* 18-bit colour (required for SPI) */
    0xB0, 1, 0x00,                /* interface mode */
    0xB1, 1, 0xA0,                /* frame rate */
    0xB4, 1, 0x02,                /* inversion control */
    0xB6, 3, 0x02, 0x02, 0x3B,    /* display function */
    0xB7, 1, 0xC6,                /* entry mode */
    0xF7, 4, 0xA9, 0x51, 0x2C, 0x82,
    0x00
};

static void delay_ms(uint32_t ms)
{
    /* +1 tick so the delay is never shorter than requested (100 Hz tick) */
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

/* buf must be DMA-capable. dc: false = command, true = data.
 * Acquires the shared SPI bus only for this transfer so SD/touch never stall. */
static esp_err_t spi_send(const uint8_t *buf, size_t len, bool dc)
{
    ESP_RETURN_ON_FALSE(s_spi, ESP_ERR_INVALID_STATE, TAG, "not initialized");

    spi_transaction_t t = {
        .length = len * 8,      /* in bits */
        .tx_buffer = buf,
    };

    ESP_RETURN_ON_ERROR(spi_device_acquire_bus(s_spi, portMAX_DELAY),
                        TAG, "acquire bus failed");
    gpio_set_level(s_dc, dc ? 1 : 0);
    esp_err_t err = spi_device_polling_transmit(s_spi, &t);
    spi_device_release_bus(s_spi);
    return err;
}

static esp_err_t send_cmd(uint8_t cmd, const uint8_t *data, size_t len)
{
    ESP_RETURN_ON_FALSE(len <= BUF_SIZE, ESP_ERR_INVALID_SIZE, TAG, "cmd data too long");
    s_buf[0] = cmd;
    ESP_RETURN_ON_ERROR(spi_send(s_buf, 1, false), TAG, "command failed");
    if (len > 0) {
        memcpy(s_buf, data, len);
        ESP_RETURN_ON_ERROR(spi_send(s_buf, len, true), TAG, "data failed");
    }
    return ESP_OK;
}

static void rgb565_to_666(uint16_t c, uint8_t *out)
{
    out[0] = (uint8_t)((c >> 8) & 0xF8);   /* red */
    out[1] = (uint8_t)((c >> 3) & 0xFC);   /* green */
    out[2] = (uint8_t)((c << 3) & 0xF8);   /* blue */
}

static bool rect_fits(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    return w > 0 && h > 0 &&
           (uint32_t)x + w <= ILI9488_WIDTH &&
           (uint32_t)y + h <= ILI9488_HEIGHT;
}

esp_err_t ili9488_init(const ili9488_config_t *config)
{
    ESP_RETURN_ON_FALSE(config && config->cs >= 0 && config->dc >= 0 && config->clock_hz > 0,
                        ESP_ERR_INVALID_ARG, TAG, "invalid config");
    ESP_RETURN_ON_FALSE(!s_spi, ESP_ERR_INVALID_STATE, TAG, "already initialized");

    s_dc = config->dc;
    s_backlight = config->backlight;

    uint64_t mask = (1ULL << config->dc);
    if (config->rst >= 0) {
        mask |= (1ULL << config->rst);
    }
    if (config->backlight >= 0) {
        mask |= (1ULL << config->backlight);
    }

    const gpio_config_t io = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio config failed");

    if (config->backlight >= 0) {
        gpio_set_level(config->backlight, 0);   /* keep dark until first frame is drawn */
    }

    const spi_device_interface_config_t dev = {
        .clock_speed_hz = config->clock_hz,
        .mode = 0,
        .spics_io_num = config->cs,             /* driver arbitrates CS on shared bus */
        .queue_size = 1,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(config->host, &dev, &s_spi),
                        TAG, "add device failed");

    if (config->rst >= 0) {
        gpio_set_level(config->rst, 1);
        delay_ms(5);
        gpio_set_level(config->rst, 0);
        delay_ms(20);
        gpio_set_level(config->rst, 1);
        delay_ms(150);
    } else {
        ESP_RETURN_ON_ERROR(send_cmd(0x01, NULL, 0), TAG, "sw reset failed");
        delay_ms(150);
    }

    const uint8_t *p = init_cmds;
    while (*p) {
        uint8_t cmd = *p++;
        uint8_t len = *p++;
        ESP_RETURN_ON_ERROR(send_cmd(cmd, p, len), TAG, "init failed");
        p += len;
    }

    ESP_RETURN_ON_ERROR(send_cmd(0x11, NULL, 0), TAG, "sleep out failed");
    delay_ms(120);
    ESP_RETURN_ON_ERROR(send_cmd(0x29, NULL, 0), TAG, "display on failed");
    delay_ms(25);
    return ESP_OK;
}

esp_err_t ili9488_set_backlight(bool on)
{
    if (s_backlight < 0) {
        return ESP_OK;
    }
    return gpio_set_level(s_backlight, on ? 1 : 0);
}

esp_err_t ili9488_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    ESP_RETURN_ON_FALSE(x0 <= x1 && y0 <= y1 &&
                        x1 < ILI9488_WIDTH && y1 < ILI9488_HEIGHT,
                        ESP_ERR_INVALID_ARG, TAG, "bad window");

    const uint8_t col[] = { (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xFF),
                            (uint8_t)(x1 >> 8), (uint8_t)(x1 & 0xFF) };
    const uint8_t row[] = { (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF),
                            (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF) };
    ESP_RETURN_ON_ERROR(send_cmd(0x2A, col, sizeof(col)), TAG, "column set failed");
    ESP_RETURN_ON_ERROR(send_cmd(0x2B, row, sizeof(row)), TAG, "row set failed");
    return send_cmd(0x2C, NULL, 0);     /* memory write */
}

esp_err_t ili9488_write_pixels(const uint16_t *colors, size_t count)
{
    ESP_RETURN_ON_FALSE(colors || count == 0, ESP_ERR_INVALID_ARG, TAG, "null pixels");
    while (count > 0) {
        size_t n = count > BUF_PIXELS ? BUF_PIXELS : count;
        for (size_t i = 0; i < n; i++) {
            rgb565_to_666(colors[i], &s_buf[i * BYTES_PER_PIXEL]);
        }
        ESP_RETURN_ON_ERROR(spi_send(s_buf, n * BYTES_PER_PIXEL, true),
                            TAG, "pixel write failed");
        colors += n;
        count -= n;
    }
    return ESP_OK;
}

esp_err_t ili9488_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            uint16_t color)
{
    ESP_RETURN_ON_FALSE(rect_fits(x, y, w, h), ESP_ERR_INVALID_ARG, TAG, "off screen");
    ESP_RETURN_ON_ERROR(ili9488_set_window(x, y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1)),
                        TAG, "window failed");

    /* send_cmd() also uses s_buf, so fill it only after setting the window */
    for (size_t i = 0; i < BUF_PIXELS; i++) {
        rgb565_to_666(color, &s_buf[i * BYTES_PER_PIXEL]);
    }

    size_t remaining = (size_t)w * h;
    while (remaining > 0) {
        size_t n = remaining > BUF_PIXELS ? BUF_PIXELS : remaining;
        ESP_RETURN_ON_ERROR(spi_send(s_buf, n * BYTES_PER_PIXEL, true),
                            TAG, "fill failed");
        remaining -= n;
    }
    return ESP_OK;
}

esp_err_t ili9488_draw_image565(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                const uint8_t *img)
{
    ESP_RETURN_ON_FALSE(img && rect_fits(x, y, w, h), ESP_ERR_INVALID_ARG,
                        TAG, "bad image");
    ESP_RETURN_ON_ERROR(ili9488_set_window(x, y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1)),
                        TAG, "window failed");

    size_t remaining = (size_t)w * h;
    while (remaining > 0) {
        size_t n = remaining > BUF_PIXELS ? BUF_PIXELS : remaining;
        for (size_t i = 0; i < n; i++, img += 2) {
            uint16_t c = (uint16_t)(img[0] | ((uint16_t)img[1] << 8));
            rgb565_to_666(c, &s_buf[i * BYTES_PER_PIXEL]);
        }
        ESP_RETURN_ON_ERROR(spi_send(s_buf, n * BYTES_PER_PIXEL, true),
                            TAG, "image write failed");
        remaining -= n;
    }
    return ESP_OK;
}