#include <inttypes.h>
#include <stdint.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "fdc2214.h"
#include "ili9488.h"

static const char *TAG = "motoalerto";

/* ---------- board wiring ---------- */
#define TFT_CS    GPIO_NUM_5
#define TFT_DC    GPIO_NUM_16
#define TFT_RST   GPIO_NUM_17
#define TFT_LED   GPIO_NUM_25   /* moved off GPIO_NUM_22 (conflicts with FDC_SCL) */
#define TFT_SCK   GPIO_NUM_18
#define TFT_MISO  GPIO_NUM_19
#define TFT_MOSI  GPIO_NUM_23

#define FDC_SDA   GPIO_NUM_21
#define FDC_SCL   GPIO_NUM_22

/* ---------- colours (RGB565) ---------- */
#define BG_COLOR  0x18E3    /* dark grey */
#define YELLOW    0xFFE0
#define BLACK     0x0000

#define ART_SIZE  16
#define ART_SCALE 16        /* 16x16 -> 256x256; maximum is 20 */

_Static_assert(ART_SIZE * ART_SCALE <= ILI9488_WIDTH, "art is wider than screen");

/* '.' = background, 'Y' = yellow, 'K' = black */
static const char *const smiley[ART_SIZE] = {
    "....YYYYYYYY....",
    "..YYYYYYYYYYYY..",
    ".YYYYYYYYYYYYYY.",
    ".YYYYYYYYYYYYYY.",
    "YYYYKKYYYYKKYYYY",
    "YYYYKKYYYYKKYYYY",
    "YYYYYYYYYYYYYYYY",
    "YYYYYYYYYYYYYYYY",
    "YYKYYYYYYYYYYKYY",
    "YYYKYYYYYYYYKYYY",
    "YYYYKKKKKKKKYYYY",
    "YYYYYYYYYYYYYYYY",
    ".YYYYYYYYYYYYYY.",
    ".YYYYYYYYYYYYYY.",
    "..YYYYYYYYYYYY..",
    "....YYYYYYYY....",
};

static uint16_t char_to_color(char c)
{
    if (c == 'Y') return YELLOW;
    if (c == 'K') return BLACK;
    return BG_COLOR;
}

static void draw_smiley(uint16_t x, uint16_t y)
{
    const uint16_t size = ART_SIZE * ART_SCALE;
    static uint16_t line[ART_SIZE * ART_SCALE];

    ESP_ERROR_CHECK(ili9488_set_window(x, y, x + size - 1, y + size - 1));
    for (uint16_t row = 0; row < size; row++) {
        const char *src = smiley[row / ART_SCALE];
        for (uint16_t col = 0; col < size; col++) {
            line[col] = char_to_color(src[col / ART_SCALE]);
        }
        ESP_ERROR_CHECK(ili9488_write_pixels(line, size));
    }
}

void app_main(void)
{
    const ili9488_config_t lcd = {
        .host = SPI3_HOST,          /* VSPI on the classic ESP32 */
        .sck = TFT_SCK,
        .mosi = TFT_MOSI,
        .miso = TFT_MISO,
        .cs = TFT_CS,
        .dc = TFT_DC,
        .rst = TFT_RST,
        .backlight = TFT_LED,
        .clock_hz = 27 * 1000 * 1000,
    };

    ESP_ERROR_CHECK(ili9488_init(&lcd));
    ESP_ERROR_CHECK(ili9488_fill_rect(0, 0, ILI9488_WIDTH, ILI9488_HEIGHT, BG_COLOR));

    draw_smiley((ILI9488_WIDTH - ART_SIZE * ART_SCALE) / 2,
                (ILI9488_HEIGHT - ART_SIZE * ART_SCALE) / 2);

    const fdc2214_config_t fdc = {
        .port = I2C_NUM_0,
        .sda = FDC_SDA,
        .scl = FDC_SCL,
        .addr = FDC2214_ADDR_LOW,   /* 0x2A (ADDR=GND); use FDC2214_ADDR_HIGH if ADDR=3V3 */
        .clock_hz = 400000,
        .f_ref_hz = 40e6,           /* set ~43e6 if use_ext_osc = false */
        .l_henry = 18e-6,           /* change to match your tank coil */
        .use_ext_osc = true,        /* false if module has no 40 MHz oscillator */
    };

    if (fdc2214_init(&fdc) != ESP_OK) {
        ESP_LOGE(TAG, "FDC2214 not found - check wiring, SD=GND, and ADDR pin.");
        return;
    }
    ESP_LOGI(TAG, "FDC2214 init OK");

    fdc2214_reading_t sample;
    while (1) {
        if (fdc2214_read_ch0(&sample) == ESP_OK) {
            ESP_LOGI(TAG, "raw=%" PRIu32 "  f=%.4f MHz  C=%.2f pF  err=0x%X",
                     sample.raw,
                     sample.freq_hz / 1e6,
                     sample.cap_pf,
                     sample.err_flags);
        } else {
            ESP_LOGW(TAG, "FDC2214 read failed");
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}