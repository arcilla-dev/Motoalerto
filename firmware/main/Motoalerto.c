#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

#include "fdc2214.h"
#include "ili9488.h"
#include "max31855.h"
#include "xpt2046.h"

static const char *TAG = "motoalerto";

/* ---------- board wiring ---------- */
/* Shared SPI3_HOST (VSPI): ILI9488 TFT + microSD + XPT2046 Touch */
#define SPI3_SCK      GPIO_NUM_18
#define SPI3_MISO     GPIO_NUM_19   /* Leave TFT SDO disconnected if it fights SD/touch */
#define SPI3_MOSI     GPIO_NUM_23

#define TFT_CS        GPIO_NUM_5
#define TFT_DC        GPIO_NUM_16
#define TFT_RST       GPIO_NUM_17
#define TFT_LED       GPIO_NUM_25

/* Proposed free pins — update these 3 #defines to match your actual wiring */
#define SD_CS         GPIO_NUM_4
#define TOUCH_CS      GPIO_NUM_32
#define TOUCH_IRQ     GPIO_NUM_33   /* GPIO_NUM_NC to poll pressure over SPI instead */

/* I2C_NUM_0 */
#define FDC_SDA       GPIO_NUM_21
#define FDC_SCL       GPIO_NUM_22

/* SPI2_HOST (HSPI) */
#define MAX31855_DO   GPIO_NUM_26
#define MAX31855_CS   GPIO_NUM_27
#define MAX31855_CLK  GPIO_NUM_13

/* ---------- SD asset & timing constants ---------- */
#define SD_MOUNT_POINT    "/sdcard"
#define BIN_STRIP_ROWS    4                                     /* 480 * 4 * 2 = 3840 B */
#define FALLBACK_BG_565   0xF7BF                                /* daylight slate #F1F5F9 */

#define LOOP_PERIOD_MS    20                                    /* 50 Hz touch polling */
#define TOUCH_COOLDOWN_MS 250
#define READ_DURATION_MS  30000                                 /* 30 s per reading step */
#define FDC_PERIOD_MS     200
#define TC_PERIOD_MS      1000

static uint8_t s_strip_buf[ILI9488_WIDTH * BIN_STRIP_ROWS * 2];

/* ---------- UI screens (480x320 RGB565 LE assets on SD card) ---------- */
typedef enum {
    SCR_HOME = 0,
    SCR_OILMENU,
    SCR_READ_PRM,
    SCR_READ_VIS,
    SCR_READ_TMP,
    SCR_SEQ_1,      /* Sequence step 1: Permittivity */
    SCR_SEQ_2,      /* Sequence step 2: Viscosity */
    SCR_SEQ_3,      /* Sequence step 3: Temperature */
    SCR_DONE_PRM,
    SCR_DONE_VIS,
    SCR_DONE_TMP,
    SCR_DONE_ALL,
} screen_t;

static const char *const s_screen_bins[] = {
    [SCR_HOME]     = SD_MOUNT_POINT "/RGB565/HOME.BIN",
    [SCR_OILMENU]  = SD_MOUNT_POINT "/RGB565/OILMENU.BIN",
    [SCR_READ_PRM] = SD_MOUNT_POINT "/RGB565/READ_PRM.BIN",
    [SCR_READ_VIS] = SD_MOUNT_POINT "/RGB565/READ_VIS.BIN",
    [SCR_READ_TMP] = SD_MOUNT_POINT "/RGB565/READ_TMP.BIN",
    [SCR_SEQ_1]    = SD_MOUNT_POINT "/RGB565/SEQ_1.BIN",
    [SCR_SEQ_2]    = SD_MOUNT_POINT "/RGB565/SEQ_2.BIN",
    [SCR_SEQ_3]    = SD_MOUNT_POINT "/RGB565/SEQ_3.BIN",
    [SCR_DONE_PRM] = SD_MOUNT_POINT "/RGB565/DONE_PRM.BIN",
    [SCR_DONE_VIS] = SD_MOUNT_POINT "/RGB565/DONE_VIS.BIN",
    [SCR_DONE_TMP] = SD_MOUNT_POINT "/RGB565/DONE_TMP.BIN",
    [SCR_DONE_ALL] = SD_MOUNT_POINT "/RGB565/DONE_ALL.BIN",
};

typedef struct {
    uint16_t x;
    uint16_t y;
    uint16_t w;
    uint16_t h;
} ui_rect_t;

/* PLACEHOLDER hitboxes — copy exact (x, y, w, h) values from LAYOUT.csv / TOUCH_MAP.png */
static const ui_rect_t HIT_HOME_OIL    = {  20,  72, 140, 220 }; /* Active: Oil Quality */
/* Vibration (middle) and Pollution (right) are greyed-out no-ops on HOME.BIN */

static const ui_rect_t HIT_BACK        = {  12,   8,  84,  40 }; /* Top-left Back / Cancel */

static const ui_rect_t HIT_OIL_PRM     = {  20,  72, 212, 108 }; /* Permittivity */
static const ui_rect_t HIT_OIL_VIS     = { 248,  72, 212, 108 }; /* Viscosity */
static const ui_rect_t HIT_OIL_TMP     = {  20, 196, 212, 108 }; /* Temperature */
static const ui_rect_t HIT_OIL_ALL     = { 248, 196, 212, 108 }; /* Read All (Sequence) */

static const ui_rect_t HIT_DONE_REPEAT = {  20, 252, 212,  52 }; /* Repeat last read */
static const ui_rect_t HIT_DONE_HOME   = { 248, 252, 212,  52 }; /* Return to Home */

static bool point_in_rect(uint16_t x, uint16_t y, ui_rect_t r)
{
    return x >= r.x && x < (uint16_t)(r.x + r.w) &&
           y >= r.y && y < (uint16_t)(r.y + r.h);
}

static void deselect_spi3_devices(void)
{
    const gpio_config_t cs_io = {
        .pin_bit_mask = (1ULL << TFT_CS) | (1ULL << SD_CS) | (1ULL << TOUCH_CS),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&cs_io));
    gpio_set_level(TFT_CS, 1);
    gpio_set_level(SD_CS, 1);
    gpio_set_level(TOUCH_CS, 1);
}

static bool mount_sdcard(sdmmc_card_t **out_card)
{
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI3_HOST;

    sdspi_device_config_t slot_cfg = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_cfg.gpio_cs = SD_CS;
    slot_cfg.host_id = SPI3_HOST;

    const esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,    /* never wipe UI assets on wiring glitch */
        .max_files = 4,
        .allocation_unit_size = 16 * 1024,
    };

    esp_err_t err = esp_vfs_fat_sdspi_mount(SD_MOUNT_POINT, &host, &slot_cfg,
                                            &mount_cfg, out_card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s (check FAT32 card, SD_CS, and TFT SDO)",
                 esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "SD card mounted at %s", SD_MOUNT_POINT);
    return true;
}

static esp_err_t draw_bin_from_sd(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open %s", path);
        return ESP_ERR_NOT_FOUND;
    }

    esp_err_t err = ESP_OK;
    for (uint16_t y = 0; y < ILI9488_HEIGHT; y += BIN_STRIP_ROWS) {
        uint16_t rows = (uint16_t)((y + BIN_STRIP_ROWS <= ILI9488_HEIGHT)
                                   ? BIN_STRIP_ROWS
                                   : (ILI9488_HEIGHT - y));
        size_t expected = (size_t)ILI9488_WIDTH * rows * 2;
        size_t got = fread(s_strip_buf, 1, expected, f);
        if (got != expected) {
            ESP_LOGE(TAG, "Short read %s at y=%u (%u/%u B)",
                     path, y, (unsigned)got, (unsigned)expected);
            err = ESP_FAIL;
            break;
        }
        err = ili9488_draw_image565(0, y, ILI9488_WIDTH, rows, s_strip_buf);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "TFT draw failed at y=%u: %s", y, esp_err_to_name(err));
            break;
        }
    }

    fclose(f);
    return err;
}

static bool show_screen(screen_t scr, bool sd_ok)
{
    ESP_LOGI(TAG, "UI -> %s", s_screen_bins[scr]);
    if (sd_ok && draw_bin_from_sd(s_screen_bins[scr]) == ESP_OK) {
        return true;
    }
    ili9488_fill_rect(0, 0, ILI9488_WIDTH, ILI9488_HEIGHT, FALLBACK_BG_565);
    return false;
}

static bool is_reading_screen(screen_t s)
{
    return s == SCR_READ_PRM || s == SCR_READ_VIS || s == SCR_READ_TMP ||
           s == SCR_SEQ_1    || s == SCR_SEQ_2    || s == SCR_SEQ_3;
}

static screen_t handle_touch(screen_t cur, screen_t *last_mode, uint16_t x, uint16_t y)
{
    switch (cur) {
    case SCR_HOME:
        if (point_in_rect(x, y, HIT_HOME_OIL)) {
            return SCR_OILMENU;
        }
        return cur; /* Vibration and Pollution are intentional no-ops */

    case SCR_OILMENU:
        if (point_in_rect(x, y, HIT_BACK))    return SCR_HOME;
        if (point_in_rect(x, y, HIT_OIL_PRM)) { *last_mode = SCR_READ_PRM; return SCR_READ_PRM; }
        if (point_in_rect(x, y, HIT_OIL_VIS)) { *last_mode = SCR_READ_VIS; return SCR_READ_VIS; }
        if (point_in_rect(x, y, HIT_OIL_TMP)) { *last_mode = SCR_READ_TMP; return SCR_READ_TMP; }
        if (point_in_rect(x, y, HIT_OIL_ALL)) { *last_mode = SCR_SEQ_1;    return SCR_SEQ_1; }
        return cur;

    case SCR_READ_PRM:
    case SCR_READ_VIS:
    case SCR_READ_TMP:
    case SCR_SEQ_1:
    case SCR_SEQ_2:
    case SCR_SEQ_3:
        if (point_in_rect(x, y, HIT_BACK)) return SCR_OILMENU;
        return cur;

    case SCR_DONE_PRM:
    case SCR_DONE_VIS:
    case SCR_DONE_TMP:
    case SCR_DONE_ALL:
        if (point_in_rect(x, y, HIT_DONE_HOME))   return SCR_HOME;
        if (point_in_rect(x, y, HIT_DONE_REPEAT)) return *last_mode;
        return cur;
    }
    return cur;
}

static screen_t next_after_timer(screen_t cur)
{
    switch (cur) {
    case SCR_READ_PRM: return SCR_DONE_PRM;
    case SCR_READ_VIS: return SCR_DONE_VIS;
    case SCR_READ_TMP: return SCR_DONE_TMP;
    case SCR_SEQ_1:    return SCR_SEQ_2;
    case SCR_SEQ_2:    return SCR_SEQ_3;
    case SCR_SEQ_3:    return SCR_DONE_ALL;
    default:           return cur;
    }
}

static void log_max31855_reading(const max31855_reading_t *r)
{
    if (!r->has_fault && !isnan(r->temp_c)) {
        ESP_LOGI(TAG, "MAX31855  Temp=%.2f C  Internal=%.2f C  Status=OK",
                 r->temp_c, r->internal_c);
        return;
    }

    char fault_str[48] = "";
    size_t pos = 0;
    if ((r->fault & MAX31855_FAULT_OPEN) && pos < sizeof(fault_str)) {
        int n = snprintf(fault_str + pos, sizeof(fault_str) - pos, "Open ");
        if (n > 0) pos += (size_t)n;
    }
    if ((r->fault & MAX31855_FAULT_SHORT_GND) && pos < sizeof(fault_str)) {
        int n = snprintf(fault_str + pos, sizeof(fault_str) - pos, "Short-GND ");
        if (n > 0) pos += (size_t)n;
    }
    if ((r->fault & MAX31855_FAULT_SHORT_VCC) && pos < sizeof(fault_str)) {
        int n = snprintf(fault_str + pos, sizeof(fault_str) - pos, "Short-VCC ");
        if (n > 0) pos += (size_t)n;
    }
    if (r->fault == 0) {
        snprintf(fault_str, sizeof(fault_str), "Wiring/Bus");
    }

    if (isnan(r->internal_c)) {
        ESP_LOGW(TAG, "MAX31855  Temp=ERR  Internal=ERR  FAULT: %s (raw=0x%08" PRIX32 ")",
                 fault_str, r->raw);
    } else {
        ESP_LOGW(TAG, "MAX31855  Temp=ERR  Internal=%.2f C  FAULT: %s",
                 r->internal_c, fault_str);
    }
}

void app_main(void)
{
    /* 1. Pull all SPI3 CS lines HIGH before bringing up the shared bus */
    deselect_spi3_devices();

    const spi_bus_config_t spi3_bus = {
        .sclk_io_num = SPI3_SCK,
        .mosi_io_num = SPI3_MOSI,
        .miso_io_num = SPI3_MISO,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = ILI9488_MAX_TRANSFER_SZ,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &spi3_bus, SPI_DMA_CH_AUTO));

    /* 2. Mount SD card */
    sdmmc_card_t *card = NULL;
    bool sd_ok = mount_sdcard(&card);

    /* 3. Initialize ILI9488 in 480x320 landscape and draw HOME before enabling backlight */
    const ili9488_config_t lcd = {
        .host = SPI3_HOST,
        .cs = TFT_CS,
        .dc = TFT_DC,
        .rst = TFT_RST,
        .backlight = TFT_LED,
        .clock_hz = 27 * 1000 * 1000,
    };
    ESP_ERROR_CHECK(ili9488_init(&lcd));

    screen_t screen = SCR_HOME;
    screen_t last_mode = SCR_READ_PRM;
    show_screen(screen, sd_ok);
    ESP_ERROR_CHECK(ili9488_set_backlight(true));

    /* 4. Initialize XPT2046 touch controller (non-fatal if not wired yet) */
    const xpt2046_config_t touch_cfg = {
        .host = SPI3_HOST,
        .cs = TOUCH_CS,
        .irq = TOUCH_IRQ,
        .clock_hz = 2 * 1000 * 1000,
        .width = ILI9488_WIDTH,
        .height = ILI9488_HEIGHT,
        .z_threshold = 400,
        /* Starting values — refine from raw (rx, ry) logs on the 4 screen corners */
        .cal = {
            .x_min = 300,
            .x_max = 3900,
            .y_min = 300,
            .y_max = 3900,
            .swap_xy = true,
            .invert_x = false,
            .invert_y = true,
        },
    };
    bool touch_ok = (xpt2046_init(&touch_cfg) == ESP_OK);
    if (touch_ok) {
        ESP_LOGI(TAG, "XPT2046 touch init OK");
    } else {
        ESP_LOGE(TAG, "XPT2046 touch init failed - check TOUCH_CS/TOUCH_IRQ.");
    }

    /* 5. Initialize FDC2214 (I2C_NUM_0) */
    const fdc2214_config_t fdc = {
        .port = I2C_NUM_0,
        .sda = FDC_SDA,
        .scl = FDC_SCL,
        .addr = FDC2214_ADDR_LOW,
        .clock_hz = 400000,
        .f_ref_hz = 40e6,
        .l_henry = 18e-6,
        .use_ext_osc = true,
    };
    bool fdc_ok = (fdc2214_init(&fdc) == ESP_OK);
    if (fdc_ok) {
        ESP_LOGI(TAG, "FDC2214 init OK");
    } else {
        ESP_LOGE(TAG, "FDC2214 not found - check wiring, SD=GND, and ADDR pin.");
    }

    /* 6. Initialize MAX31855 (SPI2_HOST) */
    const max31855_config_t tc = {
        .host = SPI2_HOST,
        .sclk = MAX31855_CLK,
        .cs = MAX31855_CS,
        .miso = MAX31855_DO,
        .clock_hz = 1000000,
    };
    ESP_LOGI(TAG, "Initializing MAX31855...");
    bool tc_ok = (max31855_init(&tc) == ESP_OK);
    if (!tc_ok) {
        ESP_LOGE(TAG, "MAX31855 failed to initialize. Check wiring.");
    }

    /* 7. Main non-blocking UI + touch + sensor loop */
    TickType_t last_fdc = xTaskGetTickCount();
    TickType_t last_tc = xTaskGetTickCount();
    TickType_t last_touch = 0;
    TickType_t read_start = 0;
    uint32_t last_sec_logged = 0;
    bool was_touched = false;

    fdc2214_reading_t fdc_sample;
    max31855_reading_t tc_sample;
    xpt2046_point_t pt;

    while (1) {
        TickType_t now = xTaskGetTickCount();

        if (touch_ok) {
            bool touched = xpt2046_read(&pt);
            if (touched && !was_touched &&
                (uint32_t)(now - last_touch) >= pdMS_TO_TICKS(TOUCH_COOLDOWN_MS)) {
                last_touch = now;
                ESP_LOGI(TAG, "TOUCH x=%u y=%u (raw=%u,%u z=%" PRId32 ")",
                         pt.x, pt.y, pt.raw_x, pt.raw_y, pt.z);
                screen_t next = handle_touch(screen, &last_mode, pt.x, pt.y);
                if (next != screen) {
                    screen = next;
                    show_screen(screen, sd_ok);
                    if (is_reading_screen(screen)) {
                        read_start = xTaskGetTickCount();
                        last_sec_logged = 0;
                    }
                }
            }
            was_touched = touched;
        }

        if (is_reading_screen(screen)) {
            uint32_t elapsed_ms = pdTICKS_TO_MS(now - read_start);
            uint32_t sec = elapsed_ms / 1000;
            if (sec > last_sec_logged && elapsed_ms < READ_DURATION_MS) {
                last_sec_logged = sec;
                ESP_LOGI(TAG, "Reading... %" PRIu32 " / %u s",
                         sec, READ_DURATION_MS / 1000);
            }
            if (elapsed_ms >= READ_DURATION_MS) {
                screen = next_after_timer(screen);
                show_screen(screen, sd_ok);
                if (is_reading_screen(screen)) {
                    read_start = xTaskGetTickCount();
                    last_sec_logged = 0;
                }
            }
        }

        if (fdc_ok && (uint32_t)(now - last_fdc) >= pdMS_TO_TICKS(FDC_PERIOD_MS)) {
            last_fdc = now;
            if (fdc2214_read_ch0(&fdc_sample) == ESP_OK) {
                ESP_LOGI(TAG, "FDC2214   raw=%" PRIu32 "  f=%.4f MHz  C=%.2f pF  err=0x%X",
                         fdc_sample.raw,
                         fdc_sample.freq_hz / 1e6,
                         fdc_sample.cap_pf,
                         fdc_sample.err_flags);
            } else {
                ESP_LOGW(TAG, "FDC2214 read failed");
            }
        }

        if (tc_ok && (uint32_t)(now - last_tc) >= pdMS_TO_TICKS(TC_PERIOD_MS)) {
            last_tc = now;
            if (max31855_read(&tc_sample) == ESP_OK) {
                log_max31855_reading(&tc_sample);
            } else {
                ESP_LOGW(TAG, "MAX31855 read failed");
            }
        }

        vTaskDelay(pdMS_TO_TICKS(LOOP_PERIOD_MS));
    }
}