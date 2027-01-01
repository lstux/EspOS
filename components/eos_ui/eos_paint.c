#include "eos_paint.h"

#include <math.h>
#include <string.h>

uint16_t eos_paint_rgb565(uint8_t red, uint8_t green, uint8_t blue)
{
    return (uint16_t)((red >> 3) << 11 | (green >> 2) << 5 | blue >> 3);
}

void eos_paint_fill(const eos_paint_t *paint, uint16_t color)
{
    const size_t count = (size_t)paint->width * paint->height;
    for (size_t i = 0; i < count; i++) paint->pixels[i] = color;
}

static void merge(eos_paint_rect_t *total, int x1, int y1, int x2, int y2)
{
    if (x1 < total->x1) total->x1 = x1;
    if (y1 < total->y1) total->y1 = y1;
    if (x2 > total->x2) total->x2 = x2;
    if (y2 > total->y2) total->y2 = y2;
}

/* A filled disc, cut at the edges of the image */
static void disc(const eos_paint_t *paint, int cx, int cy, int radius, uint16_t color, eos_paint_rect_t *changed)
{
    for (int dy = -radius; dy <= radius; dy++) {
        const int y = cy + dy;
        if (y < 0 || y >= paint->height) continue;
        const int half = (int)(sqrtf((float)(radius * radius - dy * dy)) + 0.5f);
        int x1 = cx - half, x2 = cx + half;
        if (x1 < 0) x1 = 0;
        if (x2 >= paint->width) x2 = paint->width - 1;
        if (x1 > x2) continue;
        uint16_t *line = paint->pixels + (size_t)y * paint->width;
        for (int x = x1; x <= x2; x++) line[x] = color;
        merge(changed, x1, y, x2, y);
    }
}

eos_paint_rect_t eos_paint_line(const eos_paint_t *paint, int x1, int y1, int x2, int y2, int diameter, uint16_t color)
{
    eos_paint_rect_t changed = { paint->width, paint->height, -1, -1 };
    const int radius = diameter > 1 ? diameter / 2 : 0;
    /* A disc every quarter of the diameter: no visible steps, and few pixels written twice */
    const int step = diameter / 4 > 1 ? diameter / 4 : 1;
    const int dx = x2 - x1, dy = y2 - y1;
    const float length = sqrtf((float)dx * dx + (float)dy * dy);
    const int count = (int)(length / step);
    for (int i = 0; i <= count; i++) {
        const float t = count ? (float)i / count : 0.0f;
        disc(paint, x1 + (int)lroundf(dx * t), y1 + (int)lroundf(dy * t), radius, color, &changed);
    }
    return changed;
}

/* ---- BMP ---- */

size_t eos_paint_bmp_row_size(int width) { return ((size_t)width * 3 + 3) & ~(size_t)3; }

size_t eos_paint_bmp_size(int width, int height)
{
    return EOS_PAINT_BMP_HEADER + eos_paint_bmp_row_size(width) * height;
}

static void put32(uint8_t *out, uint32_t value)
{
    for (int i = 0; i < 4; i++) out[i] = (uint8_t)(value >> (8 * i));
}

void eos_paint_bmp_header(uint8_t *out, int width, int height)
{
    memset(out, 0, EOS_PAINT_BMP_HEADER);
    out[0] = 'B';
    out[1] = 'M';
    put32(out + 2, (uint32_t)eos_paint_bmp_size(width, height));
    put32(out + 10, EOS_PAINT_BMP_HEADER);      /* where the pixels begin */
    put32(out + 14, 40);                        /* size of the next part */
    put32(out + 18, (uint32_t)width);
    put32(out + 22, (uint32_t)height);          /* positive: the lines come from the bottom */
    out[26] = 1;                                /* planes */
    out[28] = 24;                               /* bits per pixel */
    put32(out + 34, (uint32_t)(eos_paint_bmp_row_size(width) * height));
    put32(out + 38, 2835);                      /* 72 dpi */
    put32(out + 42, 2835);
}

size_t eos_paint_bmp_row(const eos_paint_t *paint, int y, uint8_t *out)
{
    const uint16_t *line = paint->pixels + (size_t)y * paint->width;
    const size_t size = eos_paint_bmp_row_size(paint->width);
    for (int x = 0; x < paint->width; x++) {
        const uint16_t p = line[x];
        const uint8_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        /* The top bits repeated in the low ones, so that white stays white */
        out[x * 3] = (uint8_t)(b << 3 | b >> 2);
        out[x * 3 + 1] = (uint8_t)(g << 2 | g >> 4);
        out[x * 3 + 2] = (uint8_t)(r << 3 | r >> 2);
    }
    memset(out + (size_t)paint->width * 3, 0, size - (size_t)paint->width * 3);
    return size;
}
