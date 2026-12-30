#include "xpt2046.h"

#include "esp_check.h"
#include "freertos/FreeRTOS.h"

#define CMD_READ_Y   0x90   /* 12-bit differential, power-down w/ PENIRQ enabled */
#define CMD_READ_Z1  0xB0
#define CMD_READ_Z2  0xC0
#define CMD_READ_X   0xD0

#define SAMPLE_COUNT 5

static const char *TAG = "xpt2046";

static spi_device_handle_t s_spi;
static xpt2046_config_t s_cfg;

static esp_err_t read_channel(uint8_t cmd, uint16_t *out)
{
    spi_transaction_t t = {
        .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA,
        .length = 24,   /* 8-bit control byte + 16 clocks to receive 12-bit result */
        .tx_data = { cmd, 0x00, 0x00 },
    };
    ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_spi, &t),
                        TAG, "read 0x%02X failed", cmd);
    *out = (uint16_t)((((uint16_t)t.rx_data[1] << 8) | t.rx_data[2]) >> 3) & 0x0FFF;
    return ESP_OK;
}

static uint16_t median5(uint16_t v[SAMPLE_COUNT])
{
    for (int i = 1; i < SAMPLE_COUNT; i++) {
        uint16_t key = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > key) {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = key;
    }
    return v[SAMPLE_COUNT / 2];
}

static uint16_t map_axis(uint16_t raw, uint16_t min_v, uint16_t max_v,
                         uint16_t span, bool invert)
{
    if (max_v == min_v || span == 0) {
        return 0;
    }
    int32_t lo = (min_v < max_v) ? min_v : max_v;
    int32_t hi = (min_v < max_v) ? max_v : min_v;
    int32_t val = raw;
    if (val < lo) val = lo;
    if (val > hi) val = hi;

    int32_t num = (min_v < max_v) ? (val - lo) : (hi - val);
    int32_t px = (num * (int32_t)(span - 1)) / (hi - lo);
    if (invert) {
        px = (int32_t)(span - 1) - px;
    }
    return (uint16_t)px;
}

esp_err_t xpt2046_init(const xpt2046_config_t *config)
{
    ESP_RETURN_ON_FALSE(config && config->cs >= 0 && config->clock_hz > 0 &&
                        config->width > 0 && config->height > 0,
                        ESP_ERR_INVALID_ARG, TAG, "invalid config");
    ESP_RETURN_ON_FALSE(!s_spi, ESP_ERR_INVALID_STATE, TAG, "already initialized");

    s_cfg = *config;

    if (config->irq >= 0) {
        /* Note: GPIOs 34/35/36/39 lack internal pull-ups on classic ESP32. */
        const gpio_config_t io = {
            .pin_bit_mask = (1ULL << config->irq),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
        };
        ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "irq gpio config failed");
    }

    const spi_device_interface_config_t dev = {
        .clock_speed_hz = config->clock_hz,
        .mode = 0,
        .spics_io_num = config->cs,
        .queue_size = 1,
    };
    return spi_bus_add_device(config->host, &dev, &s_spi);
}

bool xpt2046_read(xpt2046_point_t *out)
{
    if (!s_spi || !out) {
        return false;
    }
    if (s_cfg.irq >= 0 && gpio_get_level(s_cfg.irq) != 0) {
        return false;
    }

    if (spi_device_acquire_bus(s_spi, portMAX_DELAY) != ESP_OK) {
        return false;
    }

    bool valid = false;
    uint16_t z1 = 0, z2 = 0;
    uint16_t xs[SAMPLE_COUNT] = { 0 };
    uint16_t ys[SAMPLE_COUNT] = { 0 };

    if (read_channel(CMD_READ_Z1, &z1) != ESP_OK ||
        read_channel(CMD_READ_Z2, &z2) != ESP_OK) {
        goto done;
    }

    int32_t z = (int32_t)z1 + 4095 - (int32_t)z2;
    if (z < (int32_t)s_cfg.z_threshold) {
        goto done;
    }

    for (int i = 0; i < SAMPLE_COUNT; i++) {
        if (read_channel(CMD_READ_X, &xs[i]) != ESP_OK ||
            read_channel(CMD_READ_Y, &ys[i]) != ESP_OK) {
            goto done;
        }
    }

    if (s_cfg.irq >= 0 && gpio_get_level(s_cfg.irq) != 0) {
        goto done;   /* finger lifted mid-burst */
    }

    valid = true;

done:
    spi_device_release_bus(s_spi);
    if (!valid) {
        return false;
    }

    uint16_t rx = median5(xs);
    uint16_t ry = median5(ys);
    uint16_t ax = s_cfg.cal.swap_xy ? ry : rx;
    uint16_t ay = s_cfg.cal.swap_xy ? rx : ry;

    out->raw_x = rx;
    out->raw_y = ry;
    out->z = z;
    out->x = map_axis(ax, s_cfg.cal.x_min, s_cfg.cal.x_max, s_cfg.width, s_cfg.cal.invert_x);
    out->y = map_axis(ay, s_cfg.cal.y_min, s_cfg.cal.y_max, s_cfg.height, s_cfg.cal.invert_y);
    return true;
}