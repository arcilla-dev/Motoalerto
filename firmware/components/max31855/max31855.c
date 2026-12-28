#include "max31855.h"

#include <inttypes.h>
#include <math.h>
#include <stddef.h>

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "max31855";

#define MAX31855_FAULT_BIT      (1U << 16)
#define MAX31855_RESERVED_MASK  ((1U << 17) | (1U << 3))
#define MAX31855_FAULT_MASK     0x07U

static spi_device_handle_t s_dev = NULL;
static spi_host_device_t s_host = SPI2_HOST;
static bool s_bus_owned = false;

static void delay_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

static void cleanup_spi(void)
{
    if (s_dev != NULL) {
        spi_bus_remove_device(s_dev);
        s_dev = NULL;
    }
    if (s_bus_owned) {
        spi_bus_free(s_host);
        s_bus_owned = false;
    }
}

static esp_err_t read_raw32(uint32_t *raw_out)
{
    spi_transaction_t t = {
        .flags = SPI_TRANS_USE_RXDATA,
        .length = 32,
        .rxlength = 32,
    };

    ESP_RETURN_ON_ERROR(spi_device_polling_transmit(s_dev, &t), TAG, "SPI read failed");

    *raw_out = ((uint32_t)t.rx_data[0] << 24) |
               ((uint32_t)t.rx_data[1] << 16) |
               ((uint32_t)t.rx_data[2] << 8)  |
               ((uint32_t)t.rx_data[3]);
    return ESP_OK;
}

static void decode_frame(uint32_t raw, max31855_reading_t *out)
{
    out->raw = raw;

    /* Catch disconnected/floating DO or bus error before inspecting fault bits */
    if (raw == 0x00000000U || raw == 0xFFFFFFFFU || (raw & MAX31855_RESERVED_MASK) != 0) {
        out->temp_c = NAN;
        out->internal_c = NAN;
        out->fault = 0;
        out->has_fault = true;
        return;
    }

    /* Internal (cold-junction) temperature: bits 15..4, signed 12-bit, 0.0625 C/LSB */
    int32_t int_counts = (int32_t)((raw >> 4) & 0x0FFFU);
    if (int_counts & 0x0800) {
        int_counts -= 0x1000;
    }
    out->internal_c = (double)int_counts * 0.0625;

    /* Fault flags: bit 16 summary or bits 2..0 (SCV / SCG / OC) */
    if ((raw & MAX31855_FAULT_BIT) || (raw & MAX31855_FAULT_MASK)) {
        out->temp_c = NAN;
        out->fault = (uint8_t)(raw & MAX31855_FAULT_MASK);
        out->has_fault = true;
        return;
    }

    /* Thermocouple temperature: bits 31..18, signed 14-bit, 0.25 C/LSB */
    int32_t tc_counts = (int32_t)((raw >> 18) & 0x3FFFU);
    if (tc_counts & 0x2000) {
        tc_counts -= 0x4000;
    }
    out->temp_c = (double)tc_counts * 0.25;
    out->fault = 0;
    out->has_fault = false;
}

esp_err_t max31855_init(const max31855_config_t *config)
{
    ESP_RETURN_ON_FALSE(config != NULL, ESP_ERR_INVALID_ARG, TAG, "config is NULL");

    if (s_dev != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    const spi_bus_config_t bus_cfg = {
        .mosi_io_num = -1,              /* MAX31855 is read-only */
        .miso_io_num = config->miso,
        .sclk_io_num = config->sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4,
    };

    const int clk_hz = (config->clock_hz > 0) ? config->clock_hz : 1000000;
    const spi_device_interface_config_t dev_cfg = {
        .clock_speed_hz = clk_hz,
        .mode = 0,                      /* CPOL = 0, CPHA = 0 */
        .spics_io_num = config->cs,
        .queue_size = 1,
    };

    s_host = config->host;
    esp_err_t ret = spi_bus_initialize(s_host, &bus_cfg, SPI_DMA_DISABLED);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed: %s", esp_err_to_name(ret));
        return ret;
    }
    s_bus_owned = true;

    ret = spi_bus_add_device(s_host, &dev_cfg, &s_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_add_device failed: %s", esp_err_to_name(ret));
        cleanup_spi();
        return ret;
    }

    /* Wait for chip to stabilize after power-up (matches Arduino delay(500)) */
    delay_ms(500);

    /* Probe once to confirm valid bus framing; an open thermocouple probe still
     * passes init with a valid internal temperature and the OC fault bit set. */
    uint32_t raw = 0;
    ret = read_raw32(&raw);
    if (ret != ESP_OK) {
        cleanup_spi();
        return ret;
    }

    if (raw == 0x00000000U || raw == 0xFFFFFFFFU || (raw & MAX31855_RESERVED_MASK) != 0) {
        ESP_LOGE(TAG, "MAX31855 invalid response: 0x%08" PRIX32 " (check wiring)", raw);
        cleanup_spi();
        return ESP_ERR_INVALID_RESPONSE;
    }

    ESP_LOGI(TAG, "MAX31855 init OK (initial raw=0x%08" PRIX32 ")", raw);
    return ESP_OK;
}

esp_err_t max31855_read(max31855_reading_t *out)
{
    ESP_RETURN_ON_FALSE(out != NULL, ESP_ERR_INVALID_ARG, TAG, "out is NULL");
    ESP_RETURN_ON_FALSE(s_dev != NULL, ESP_ERR_INVALID_STATE, TAG, "not initialized");

    uint32_t raw = 0;
    ESP_RETURN_ON_ERROR(read_raw32(&raw), TAG, "read failed");

    decode_frame(raw, out);
    return ESP_OK;
}