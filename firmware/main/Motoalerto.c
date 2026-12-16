#include <stdint.h>

#include "ili9488.h"

/* ---------- board wiring ---------- */
#define TFT_CS    GPIO_NUM_5
#define TFT_DC    GPIO_NUM_16
#define TFT_RST   GPIO_NUM_17
#define TFT_LED   GPIO_NUM_22
#define TFT_SCK   GPIO_NUM_18
#define TFT_MISO  GPIO_NUM_19
#define TFT_MOSI  GPIO_NUM_23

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

    /* To show your own Image2Lcd picture instead:
     * ESP_ERROR_CHECK(ili9488_draw_image565(0, 0, 40, 40, gImage_myPicture));
     */
}
