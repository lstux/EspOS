#include "eos_gfx.h"
#include "eos_board.h"
#include "eos_display.h"
#include "eos_display_priv.h"
#include "eos_fonts.h"
#include "eos_input.h"
#include "eos_panel.h"

#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

/* Pixels are prepared here, one band of the screen at a time */
static uint16_t *s_band;
static int s_band_pixels;
/* The task that draws. It holds the display lock, which stops LVGL. */
static TaskHandle_t s_owner;

static bool allowed(void) { return s_owner && s_owner == xTaskGetCurrentTaskHandle(); }

static uint16_t to_panel(eos_color_t color) { return eos_panel_swapped ? __builtin_bswap16(color) : color; }

int eos_gfx_width(void) { return eos_screen_width(); }
int eos_gfx_height(void) { return eos_screen_height(); }

esp_err_t eos_gfx_begin(void)
{
    if (allowed()) return ESP_OK;
    esp_err_t err = eos_display_start();        /* already done, except in a standalone app */
    if (err != ESP_OK) return err;
    eos_display_lock();
    size_t size;
    s_band = (uint16_t *)eos_display_buffer(&size);
    s_band_pixels = size / 2;
    s_owner = xTaskGetCurrentTaskHandle();
    /* LVGL may still be sending its last band from this buffer */
    eos_panel_wait();
    eos_key_grab(true);
    return ESP_OK;
}

void eos_gfx_end(void)
{
    if (!allowed()) return;
    if (eos_panel_frame_wait) eos_panel_frame_wait();      /* the app may free the picture next */
    s_owner = NULL;
    eos_key_grab(false);
    lv_obj_invalidate(lv_screen_active());
    eos_display_unlock();
}

/* Cuts what is off the screen. @return false when nothing is left */
static bool clip(int x, int y, int width, int height, lv_area_t *out)
{
    out->x1 = LV_MAX(x, 0);
    out->y1 = LV_MAX(y, 0);
    out->x2 = LV_MIN(x + width, eos_gfx_width()) - 1;
    out->y2 = LV_MIN(y + height, eos_gfx_height()) - 1;
    return allowed() && out->x1 <= out->x2 && out->y1 <= out->y2;
}

/* Cuts @a rest into bands that fit in the buffer. @return false when there are no more */
static bool next_band(lv_area_t *rest, lv_area_t *band)
{
    if (rest->y1 > rest->y2) return false;
    *band = *rest;
    band->y2 = LV_MIN(rest->y2, rest->y1 + s_band_pixels / lv_area_get_width(rest) - 1);
    rest->y1 = band->y2 + 1;
    return true;
}

void eos_gfx_fill(int x, int y, int width, int height, eos_color_t color)
{
    lv_area_t rest, band;
    if (!clip(x, y, width, height, &rest)) return;
    const uint16_t pixel = to_panel(color);
    const int count = LV_MIN((int)lv_area_get_size(&rest), s_band_pixels);
    for (int i = 0; i < count; i++) s_band[i] = pixel;
    while (next_band(&rest, &band)) eos_panel_write(&band, (const uint8_t *)s_band);
}

void eos_gfx_bitmap(int x, int y, int width, int height, const eos_color_t *pixels)
{
    lv_area_t rest, band;
    if (!clip(x, y, width, height, &rest)) return;
    while (next_band(&rest, &band)) {
        uint16_t *out = s_band;
        for (int row = band.y1; row <= band.y2; row++) {
            const eos_color_t *in = pixels + (row - y) * width + (band.x1 - x);
            for (int column = band.x1; column <= band.x2; column++) *out++ = to_panel(*in++);
        }
        eos_panel_write(&band, (const uint8_t *)s_band);
    }
}

esp_err_t eos_gfx_frame(const eos_color_t *pixels, int columns, int rows)
{
    if (!allowed() || !eos_panel_frame) return ESP_ERR_NOT_SUPPORTED;
    return eos_panel_frame(pixels, columns, rows);
}

/* ---- Shapes ---- */

void eos_gfx_rect(int x, int y, int width, int height, eos_color_t color)
{
    if (width <= 0 || height <= 0) return;
    eos_gfx_fill(x, y, width, 1, color);
    eos_gfx_fill(x, y + height - 1, width, 1, color);
    eos_gfx_fill(x, y, 1, height, color);
    eos_gfx_fill(x + width - 1, y, 1, height, color);
}

/* Bresenham, sent as runs of pixels in a row or a column, as each transfer is costly */
void eos_gfx_line(int x0, int y0, int x1, int y1, eos_color_t color)
{
    const int dx = abs(x1 - x0), dy = abs(y1 - y0);
    const int step_x = x0 < x1 ? 1 : -1, step_y = y0 < y1 ? 1 : -1;
    int error = dx - dy;
    int start_x = x0, start_y = y0;
    while (true) {
        const bool done = x0 == x1 && y0 == y1;
        const int x = x0, y = y0;
        const int twice = 2 * error;
        if (!done && twice > -dy) { error -= dy; x0 += step_x; }
        if (!done && twice < dx) { error += dx; y0 += step_y; }
        if (done || (dx >= dy ? y0 != y : x0 != x)) {
            eos_gfx_fill(LV_MIN(start_x, x), LV_MIN(start_y, y), abs(x - start_x) + 1, abs(y - start_y) + 1, color);
            start_x = x0;
            start_y = y0;
        }
        if (done) return;
    }
}

/* The half width of a circle at each distance from its centre */
static int half_width(int radius, int distance)
{
    int x = 0;
    while ((x + 1) * (x + 1) + distance * distance <= radius * radius + radius) x++;
    return x;
}

void eos_gfx_disc(int x, int y, int radius, eos_color_t color)
{
    for (int d = 0; d <= radius; d++) {
        const int half = half_width(radius, d);
        eos_gfx_fill(x - half, y - d, 2 * half + 1, 1, color);
        if (d) eos_gfx_fill(x - half, y + d, 2 * half + 1, 1, color);
    }
}

void eos_gfx_circle(int x, int y, int radius, eos_color_t color)
{
    for (int d = 0; d <= radius; d++) {
        const int outer = half_width(radius, d);
        /* Joins the row above without a gap */
        const int inner = d < radius ? LV_MIN(half_width(radius, d + 1) + 1, outer) : 0;
        const int length = outer - inner + 1;
        for (int side = d ? -1 : 1; side <= 1; side += 2) {
            eos_gfx_fill(x + inner, y + side * d, length, 1, color);
            eos_gfx_fill(x - outer, y + side * d, length, 1, color);
        }
    }
}

/* ---- Text ---- */

static const lv_font_t *font_of(eos_font_t font)
{
    return font == EOS_FONT_BIG ? &eos_font_big : font == EOS_FONT_MONO ? &eos_font_mono : &eos_font_text;
}

/* Reads one UTF-8 character. Up to 3 bytes: the fonts have nothing beyond. */
static uint32_t next_char(const char **text)
{
    const uint8_t *s = (const uint8_t *)*text;
    uint32_t c = *s;
    int length = 1;
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        c = (s[0] & 0x1F) << 6 | (s[1] & 0x3F);
        length = 2;
    } else if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        c = (s[0] & 0x0F) << 12 | (s[1] & 0x3F) << 6 | (s[2] & 0x3F);
        length = 3;
    }
    if (*s) *text += length;
    return c;
}

int eos_gfx_text_height(eos_font_t font) { return font_of(font)->line_height; }

int eos_gfx_text_width(const char *text, eos_font_t font)
{
    int width = 0;
    uint32_t c;
    while ((c = next_char(&text)) != 0) {
        const char *after = text;
        width += lv_font_get_glyph_width(font_of(font), c, next_char(&after));
    }
    return width;
}

/* @a level: 0 (background) to 15 (color) */
static uint16_t blend(eos_color_t color, eos_color_t background, int level)
{
    const int r = ((color >> 11) * level + (background >> 11) * (15 - level)) / 15;
    const int g = ((color >> 5 & 0x3F) * level + (background >> 5 & 0x3F) * (15 - level)) / 15;
    const int b = ((color & 0x1F) * level + (background & 0x1F) * (15 - level)) / 15;
    return to_panel(r << 11 | g << 5 | b);
}

/* Adds to the band the part of a glyph that it covers. (x, y): top left of the glyph's image. */
static void draw_glyph(const lv_font_glyph_dsc_t *glyph, int x, int y, const lv_area_t *band, const uint16_t *levels)
{
    const lv_font_fmt_txt_dsc_t *font = glyph->resolved_font->dsc;
    if (font->bitmap_format != LV_FONT_FMT_TXT_PLAIN || font->bpp != 4) return;
    /* Two pixels per byte, without padding between the rows */
    const uint8_t *image = font->glyph_bitmap + font->glyph_dsc[glyph->gid.index].bitmap_index;
    const int stride = lv_area_get_width(band);
    for (int row = LV_MAX(y, band->y1); row <= LV_MIN(y + glyph->box_h - 1, band->y2); row++) {
        for (int column = LV_MAX(x, band->x1); column <= LV_MIN(x + glyph->box_w - 1, band->x2); column++) {
            const int index = (row - y) * glyph->box_w + column - x;
            const int level = index & 1 ? image[index >> 1] & 0x0F : image[index >> 1] >> 4;
            if (level) s_band[(row - band->y1) * stride + column - band->x1] = levels[level];
        }
    }
}

int eos_gfx_text(int x, int y, const char *text, eos_font_t font_id, eos_color_t color, eos_color_t background)
{
    const lv_font_t *font = font_of(font_id);
    const int width = eos_gfx_text_width(text, font_id);
    lv_area_t rest, band;
    if (!clip(x, y, width, font->line_height, &rest)) return width;
    uint16_t levels[16];
    for (int i = 0; i < 16; i++) levels[i] = blend(color, background, i);

    while (next_band(&rest, &band)) {
        const int count = lv_area_get_size(&band);
        for (int i = 0; i < count; i++) s_band[i] = levels[0];
        const char *rest_of_text = text;
        int pen = x;
        uint32_t c;
        while ((c = next_char(&rest_of_text)) != 0 && pen <= band.x2) {
            const char *after = rest_of_text;
            lv_font_glyph_dsc_t glyph;
            if (!lv_font_get_glyph_dsc(font, &glyph, c, next_char(&after))) continue;
            const int top = y + font->line_height - font->base_line - glyph.box_h - glyph.ofs_y;
            if (glyph.box_w) draw_glyph(&glyph, pen + glyph.ofs_x, top, &band, levels);
            pen += glyph.adv_w;
        }
        eos_panel_write(&band, (const uint8_t *)s_band);
    }
    return width;
}
