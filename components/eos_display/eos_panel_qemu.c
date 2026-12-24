/*
 * The virtual screen of Espressif's emulator. The registers are those of the esp_lcd_qemu_rgb component. That
 * component waits until the emulator has read the pixels, which it only does when somebody looks at the screen.
 * Here the image is kept in the emulator's own frame buffer instead, so nothing has to wait.
 */
#include "eos_panel.h"
#include "eos_board.h"
#include "sdkconfig.h"

#if CONFIG_EOS_BOARD_QEMU
#include <string.h>

typedef volatile struct {
    uint32_t version;
    uint32_t size;              /* width << 16 | height, as the next two */
    uint32_t update_from;
    uint32_t update_to;
    uint32_t update_content;    /* address of the pixels */
    uint32_t update;
    uint32_t bits_per_pixel;
} screen_t;

#define SCREEN ((screen_t *)0x21000000)
#define FRAME_BUFFER ((uint8_t *)0x20000000)

static void write_pixels(const lv_area_t *area, const uint8_t *pixels)
{
    const int stride = eos_board()->display.width * 2;
    const int length = lv_area_get_width(area) * 2;
    for (int y = area->y1; y <= area->y2; y++, pixels += length) {
        memcpy(FRAME_BUFFER + y * stride + area->x1 * 2, pixels, length);
    }
    SCREEN->update = 1;
}

static void no_wait(void) {}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    write_pixels(area, pixels);
    lv_display_flush_ready(display);
}

esp_err_t eos_panel_qemu_init(lv_display_t *display)
{
    const uint32_t size = eos_board()->display.width << 16 | eos_board()->display.height;
    SCREEN->size = size;
    SCREEN->bits_per_pixel = 16;
    SCREEN->update_from = 0;
    SCREEN->update_to = size;
    SCREEN->update_content = (uint32_t)FRAME_BUFFER;
    eos_panel_write = write_pixels;
    eos_panel_wait = no_wait;
    eos_panel_swapped = false;
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(display, flush);
    return ESP_OK;
}
#else
esp_err_t eos_panel_qemu_init(lv_display_t *display) { return ESP_ERR_NOT_SUPPORTED; }
#endif
