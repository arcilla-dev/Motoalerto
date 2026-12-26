#include "fdc2214.h"

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* Registers */
#define REG_DATA_CH0         0x00
#define REG_DATA_LSB_CH0     0x01
#define REG_RCOUNT_CH0       0x08
#define REG_SETTLECOUNT_CH0  0x10
#define REG_CLOCK_DIV_CH0    0x14
#define REG_STATUS           0x18
#define REG_ERROR_CONFIG     0x19
#define REG_CONFIG           0x1A
#define REG_MUX_CONFIG       0x1B
#define REG_RESET_DEV        0x1C
#define REG_DRIVE_CURR_CH0   0x1E
#define REG_MANUFACTURER_ID  0x7E
#define REG_DEVICE_ID        0x7F

#define I2C_TIMEOUT_MS       100
#define TWO_POW_28           268435456.0
#define FDC2214_TWO_PI       6.28318530717958647692

static const char *TAG = "fdc2214";

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;
static double s_f_ref_hz;
static double s_l_henry;

static void delay_ms(uint32_t ms)
{
    /* +1 tick so the delay is never shorter than requested (100 Hz tick) */
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}

static esp_err_t write_reg(uint8_t reg, uint16_t val)
{
    const uint8_t tx[3] = {
        reg,
        (uint8_t)(val >> 8),
        (uint8_t)(val & 0xFF),
    };
    return i2c_master_transmit(s_dev, tx, sizeof(tx), I2C_TIMEOUT_MS);
}

static esp_err_t read_reg(uint8_t reg, uint16_t *out)
{
    uint8_t rx[2] = { 0 };
    ESP_RETURN_ON_ERROR(
        i2c_master_transmit_receive(s_dev, &reg, 1, rx, sizeof(rx), I2C_TIMEOUT_MS),
        TAG, "read reg 0x%02X failed", reg);
    *out = ((uint16_t)rx[0] << 8) | rx[1];
    return ESP_OK;
}

static void cleanup_i2c(void)
{
    if (s_dev) {
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
    }
    if (s_bus) {
        i2c_del_master_bus(s_bus);
        s_bus = NULL;
    }
}

esp_err_t fdc2214_init(const fdc2214_config_t *config)
{
    ESP_RETURN_ON_FALSE(config && config->f_ref_hz > 0.0 && config->l_henry > 0.0,
                        ESP_ERR_INVALID_ARG, TAG, "invalid config");

    if (s_dev || s_bus) {
        cleanup_i2c();
    }

    s_f_ref_hz = config->f_ref_hz;
    s_l_henry = config->l_henry;

    const i2c_master_bus_config_t bus_cfg = {
        .i2c_port = config->port,
        .sda_io_num = config->sda,
        .scl_io_num = config->scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus failed: %s", esp_err_to_name(err));
        return err;
    }

    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = config->addr,
        .scl_speed_hz = config->clock_hz,
    };
    err = i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2c_master_bus_add_device failed: %s", esp_err_to_name(err));
        goto fail;
    }

    err = write_reg(REG_RESET_DEV, 0x8000);   /* software reset */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "reset failed (check wiring/ADDR/SD): %s", esp_err_to_name(err));
        goto fail;
    }
    delay_ms(10);

    uint16_t mfg = 0;
    uint16_t dev = 0;
    if ((err = read_reg(REG_MANUFACTURER_ID, &mfg)) != ESP_OK) goto fail;
    if ((err = read_reg(REG_DEVICE_ID, &dev)) != ESP_OK) goto fail;

    ESP_LOGI(TAG, "Manufacturer ID: 0x%04X (expect 0x%04X)", mfg, FDC2214_MFG_ID);
    ESP_LOGI(TAG, "Device ID:       0x%04X (expect 0x%04X)", dev, FDC2214_DEV_ID);
    if (mfg != FDC2214_MFG_ID) {
        err = ESP_ERR_NOT_FOUND;
        goto fail;
    }
    if (dev != FDC2214_DEV_ID) {
        ESP_LOGW(TAG, "Unexpected device ID 0x%04X (continuing)", dev);
    }

    if ((err = write_reg(REG_RCOUNT_CH0,      0xFFFF)) != ESP_OK) goto fail; /* max resolution */
    if ((err = write_reg(REG_SETTLECOUNT_CH0, 0x0400)) != ESP_OK) goto fail; /* settling time */
    if ((err = write_reg(REG_CLOCK_DIV_CH0,   0x1001)) != ESP_OK) goto fail; /* FIN_SEL=1, FREF_DIV=1 */
    if ((err = write_reg(REG_DRIVE_CURR_CH0,  0x8000)) != ESP_OK) goto fail; /* sensor drive current */
    if ((err = write_reg(REG_ERROR_CONFIG,    0x0000)) != ESP_OK) goto fail;
    if ((err = write_reg(REG_MUX_CONFIG,      0x020D)) != ESP_OK) goto fail; /* ch0 only, 10 MHz deglitch */
    if ((err = write_reg(REG_CONFIG, config->use_ext_osc ? 0x1E01 : 0x1C01)) != ESP_OK) goto fail;

    delay_ms(10);
    return ESP_OK;

fail:
    cleanup_i2c();
    return err;
}

esp_err_t fdc2214_read_ch0(fdc2214_reading_t *out)
{
    ESP_RETURN_ON_FALSE(out, ESP_ERR_INVALID_ARG, TAG, "null output");
    ESP_RETURN_ON_FALSE(s_dev, ESP_ERR_INVALID_STATE, TAG, "not initialized");

    uint16_t msw = 0;
    uint16_t lsw = 0;
    /* Read MSW first so the FDC2214 latches the matching lower 16 bits */
    ESP_RETURN_ON_ERROR(read_reg(REG_DATA_CH0, &msw), TAG, "MSW read failed");
    ESP_RETURN_ON_ERROR(read_reg(REG_DATA_LSB_CH0, &lsw), TAG, "LSW read failed");

    uint32_t raw = ((uint32_t)(msw & 0x0FFF) << 16) | lsw;
    /* f_sensor = (FIN_SEL_factor * f_ref * raw) / 2^28  (factor = 1 here) */
    double f_sensor = (s_f_ref_hz * (double)raw) / TWO_POW_28;
    double cap_pf = 0.0;
    if (raw > 0) {
        double omega = FDC2214_TWO_PI * f_sensor;
        cap_pf = (1.0 / (s_l_henry * omega * omega)) * 1e12;
    }

    out->raw = raw;
    out->err_flags = (uint8_t)((msw >> 12) & 0x0F);
    out->freq_hz = f_sensor;
    out->cap_pf = cap_pf;
    return ESP_OK;
}