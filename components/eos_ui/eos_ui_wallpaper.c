/* The background of the home screen on huge displays: soft waves in the colours of the theme, drawn once in the PSRAM. */
#include "eos_ui_priv.h"
#include "sdkconfig.h"

#if CONFIG_EOS_UI_HUGE
#include <math.h>
#include "esp_heap_caps.h"

#define WAVES 3

static lv_image_dsc_t s_image;
static uint16_t *s_pixels;

/* 0 to 255 in, with a threshold that hides the steps of the 16-bit colours */
static uint16_t to_rgb565(const int *rgb, int threshold)
{
    const int r = LV_MIN(rgb[0] + threshold / 2, 255), g = LV_MIN(rgb[1] + threshold / 4, 255), b = LV_MIN(rgb[2] + threshold / 2, 255);
    return (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
}

void eos_ui_wallpaper_make(void)
{
    static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    /* Height of the middle, half height and length of each wave, in parts of the display */
    static const float shapes[WAVES][3] = { { 0.50f, 0.13f, 1.3f }, { 0.68f, 0.10f, 0.9f }, { 0.84f, 0.07f, 0.7f } };
    if (eos_ui_layout()->level != EOS_UI_HUGE) return;
    const int width = eos_ui_width(), height = eos_ui_height();
    const size_t size = (size_t)width * height * sizeof(*s_pixels);
    if (!s_pixels) s_pixels = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    if (!s_pixels) return;

    const lv_color_t from = EOS_COLOR_WALLPAPER, to = EOS_COLOR_BACKGROUND, accent = EOS_COLOR_ACCENT;
    for (int x = 0; x < width; x++) {
        int waves[WAVES];
        for (int i = 0; i < WAVES; i++) {
            waves[i] = height * (shapes[i][0] + shapes[i][1] * sinf(6.2832f * x / (width * shapes[i][2]) + 1.9f * i));
        }
        for (int y = 0; y < height; y++) {
            /* A slanted gradient, and a little more of the accent colour below each wave, less and less */
            const int down = y * 220 / height + x * 35 / width;
            int tint = 0;
            for (int i = 0; i < WAVES; i++) {
                const int depth = y - waves[i];
                if (depth >= 0) tint += LV_MAX(26 - depth * 26 / (height / 2), 0);
            }
            const int mix = LV_CLAMP(0, down, 255);
            const int base[] = { from.red + (to.red - from.red) * mix / 255, from.green + (to.green - from.green) * mix / 255,
                                 from.blue + (to.blue - from.blue) * mix / 255 };
            const int rgb[] = { base[0] + (accent.red - base[0]) * tint / 255, base[1] + (accent.green - base[1]) * tint / 255,
                                base[2] + (accent.blue - base[2]) * tint / 255 };
            s_pixels[y * width + x] = to_rgb565(rgb, bayer[y & 3][x & 3]);
        }
    }
    s_image = (lv_image_dsc_t){
        .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = width, .h = height, .stride = width * sizeof(*s_pixels) },
        .data_size = size, .data = (const uint8_t *)s_pixels,
    };
    lv_image_cache_drop(&s_image);
}

bool eos_ui_wallpaper_apply(lv_obj_t *root, bool shown)
{
    lv_obj_set_style_bg_image_src(root, shown && s_pixels ? &s_image : NULL, 0);
    return s_pixels != NULL;
}
#else
void eos_ui_wallpaper_make(void) {}
bool eos_ui_wallpaper_apply(lv_obj_t *root, bool shown) { return false; }
#endif
