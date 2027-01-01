/* Shapes and letters drawn into the picture of Orol. */
#pragma GCC optimize("O3")

#include <math.h>
#include <string.h>
#include "orol.h"

static uint16_t *s_frame;

void draw_to(uint16_t *frame) { s_frame = frame; }

static inline uint16_t mix(uint16_t under, uint16_t over, unsigned alpha)
{
    const uint32_t a = (under | (uint32_t)under << 16) & 0x07E0F81F, b = (over | (uint32_t)over << 16) & 0x07E0F81F;
    const uint32_t m = ((a * (32 - alpha) + b * alpha) >> 5) & 0x07E0F81F;
    return (uint16_t)(m | m >> 16);
}

/* One column from @a low to @a high, the pixels at both ends taking their share. @a alpha of 32 */
static void span(int x, float low, float high, uint16_t colour, unsigned alpha)
{
    if (x < 0 || x >= WIDTH) return;
    if (low < 0) low = 0;
    if (high > HEIGHT) high = HEIGHT;
    if (high <= low) return;
    uint16_t *column = s_frame + x * HEIGHT;
    const int first = (int)low, last = (int)high;
    if (first == last) {
        column[first] = mix(column[first], colour, (unsigned)((high - low) * alpha));
        return;
    }
    column[first] = mix(column[first], colour, (unsigned)((first + 1 - low) * alpha));
    if (alpha >= 32) for (int k = first + 1; k < last; k++) column[k] = colour;
    else for (int k = first + 1; k < last; k++) column[k] = mix(column[k], colour, alpha);
    if (last < HEIGHT) column[last] = mix(column[last], colour, (unsigned)((high - last) * alpha));
}

void draw_shape(const point_t *points, int count, uint16_t colour, const int16_t *hidden)
{
    float left = points[0].x, right = points[0].x;
    for (int i = 1; i < count; i++) {
        if (points[i].x < left) left = points[i].x;
        if (points[i].x > right) right = points[i].x;
    }
    if (right < 0 || left >= WIDTH) return;
    if (left < 0) left = 0;
    if (right > WIDTH - 1) right = WIDTH - 1;
    for (int x = (int)left + ((float)(int)left < left); x <= (int)right; x++) {    /* no ceilf() is lent to apps */
        float low = 1e9f, high = -1e9f;
        for (int i = 0; i < count; i++) {
            const point_t a = points[i], b = points[(i + 1) % count];
            if ((x < a.x && x < b.x) || (x > a.x && x > b.x) || a.x == b.x) continue;
            const float y = a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
            if (y < low) low = y;
            if (y > high) high = y;
        }
        if (hidden && low < hidden[x]) low = hidden[x];
        span(x, low, high, colour, 32);
    }
}

/* The pixels of a column that are whole, without blending: for the many small things on the ground */
static inline void solid(int x, float low, float high, uint16_t colour, const int16_t *hidden)
{
    int from = (int)(low + 0.5f), to = (int)(high + 0.5f);
    if (hidden && from < hidden[x]) from = hidden[x];
    if (from < 0) from = 0;
    if (to > HEIGHT) to = HEIGHT;
    uint16_t *column = s_frame + x * HEIGHT;
    for (int k = from; k < to; k++) column[k] = colour;
}

void draw_rect(float left, float bottom, float width, float height, uint16_t colour, const int16_t *hidden)
{
    int x = (int)(left + 0.5f), end = (int)(left + width + 0.5f);
    if (x < 0) x = 0;
    if (end > WIDTH) end = WIDTH;
    for (; x < end; x++) solid(x, bottom, bottom + height, colour, hidden);
}

void draw_peak(float x, float bottom, float half, float height, uint16_t colour, const int16_t *hidden)
{
    if (half < 0.5f) half = 0.5f;
    int column = (int)(x - half + 0.5f), end = (int)(x + half + 0.5f);
    if (column < 0) column = 0;
    if (end > WIDTH) end = WIDTH;
    const float slope = height / half;
    for (; column < end; column++) {
        const float from_middle = column + 0.5f - x;
        solid(column, bottom, bottom + height - slope * (from_middle < 0 ? -from_middle : from_middle), colour, hidden);
    }
}

void draw_glow(float x, float y, float rx, float ry, uint16_t colour, int alpha, const int16_t *hidden)
{
    if (rx < 0.5f || x + rx < 0 || x - rx >= WIDTH) return;
    for (int column = (int)(x - rx); column <= (int)(x + rx); column++) {
        if (column < 0 || column >= WIDTH) continue;
        const float d = (column - x) / rx, o = 1 - d * d;
        if (o <= 0) continue;
        const float half = sqrtf(o) * ry, floor = hidden ? hidden[column] : 0;
        span(column, y - half > floor ? y - half : floor, y + half, colour, alpha);
    }
}

void draw_ring(float x, float y, float outer, float inner, uint16_t colour, int alpha, const int16_t *hidden)
{
    for (int column = (int)(x - outer); column <= (int)(x + outer); column++) {
        if (column < 0 || column >= WIDTH) continue;
        const float d = column - x, o = outer * outer - d * d, n = inner * inner - d * d;
        if (o <= 0) continue;
        const float big = sqrtf(o), little = n > 0 ? sqrtf(n) : 0;
        const float floor = hidden ? hidden[column] : 0;
        if (n > 0) {
            span(column, y - big > floor ? y - big : floor, y - little, colour, alpha);
            span(column, y + little > floor ? y + little : floor, y + big, colour, alpha);
        } else {
            span(column, y - big > floor ? y - big : floor, y + big, colour, alpha);
        }
    }
}

/* 5 x 7, by columns, the top dot in the lowest bit */
static const char s_characters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:./-+!";
static const uint8_t s_dots[][5] = {
    { 0x7E, 0x11, 0x11, 0x11, 0x7E }, { 0x7F, 0x49, 0x49, 0x49, 0x36 }, { 0x3E, 0x41, 0x41, 0x41, 0x22 }, { 0x7F, 0x41, 0x41, 0x22, 0x1C },
    { 0x7F, 0x49, 0x49, 0x49, 0x41 }, { 0x7F, 0x09, 0x09, 0x09, 0x01 }, { 0x3E, 0x41, 0x49, 0x49, 0x7A }, { 0x7F, 0x08, 0x08, 0x08, 0x7F },
    { 0x00, 0x41, 0x7F, 0x41, 0x00 }, { 0x20, 0x40, 0x41, 0x3F, 0x01 }, { 0x7F, 0x08, 0x14, 0x22, 0x41 }, { 0x7F, 0x40, 0x40, 0x40, 0x40 },
    { 0x7F, 0x02, 0x0C, 0x02, 0x7F }, { 0x7F, 0x04, 0x08, 0x10, 0x7F }, { 0x3E, 0x41, 0x41, 0x41, 0x3E }, { 0x7F, 0x09, 0x09, 0x09, 0x06 },
    { 0x3E, 0x41, 0x51, 0x21, 0x5E }, { 0x7F, 0x09, 0x19, 0x29, 0x46 }, { 0x46, 0x49, 0x49, 0x49, 0x31 }, { 0x01, 0x01, 0x7F, 0x01, 0x01 },
    { 0x3F, 0x40, 0x40, 0x40, 0x3F }, { 0x1F, 0x20, 0x40, 0x20, 0x1F }, { 0x3F, 0x40, 0x38, 0x40, 0x3F }, { 0x63, 0x14, 0x08, 0x14, 0x63 },
    { 0x07, 0x08, 0x70, 0x08, 0x07 }, { 0x61, 0x51, 0x49, 0x45, 0x43 },
    { 0x3E, 0x51, 0x49, 0x45, 0x3E }, { 0x00, 0x42, 0x7F, 0x40, 0x00 }, { 0x42, 0x61, 0x51, 0x49, 0x46 }, { 0x21, 0x41, 0x45, 0x4B, 0x31 },
    { 0x18, 0x14, 0x12, 0x7F, 0x10 }, { 0x27, 0x45, 0x45, 0x45, 0x39 }, { 0x3C, 0x4A, 0x49, 0x49, 0x30 }, { 0x01, 0x71, 0x09, 0x05, 0x03 },
    { 0x36, 0x49, 0x49, 0x49, 0x36 }, { 0x06, 0x49, 0x49, 0x29, 0x1E },
    { 0x00, 0x36, 0x36, 0x00, 0x00 }, { 0x00, 0x60, 0x60, 0x00, 0x00 }, { 0x20, 0x10, 0x08, 0x04, 0x02 }, { 0x08, 0x08, 0x08, 0x08, 0x08 },
    { 0x08, 0x08, 0x3E, 0x08, 0x08 }, { 0x00, 0x00, 0x5F, 0x00, 0x00 },
};

static void block(int x, int y, int size, uint16_t colour)
{
    for (int i = x < 0 ? -x : 0; i < size && x + i < WIDTH; i++) {
        for (int j = 0; j < size; j++) {
            if (y + j >= 0 && y + j < HEIGHT) s_frame[(x + i) * HEIGHT + HEIGHT - 1 - (y + j)] = colour;
        }
    }
}

int text_width(int size, const char *text) { return (int)strlen(text) * 6 * size - size; }

int draw_text(int x, int y, int size, uint16_t colour, const char *text)
{
    /* The shadow first, for the sky and the snow */
    for (int pass = 0; pass < 2; pass++) {
        const int shift = pass ? 0 : (size + 1) / 2;
        int at = x;
        for (const char *c = text; *c; c++, at += 6 * size) {
            const char *found = strchr(s_characters, *c);
            if (!found || !*c) continue;
            const uint8_t *dots = s_dots[found - s_characters];
            for (int column = 0; column < 5; column++) {
                for (int row = 0; row < 7; row++) {
                    if (dots[column] & 1 << row) block(at + column * size + shift, y + row * size + shift, size, pass ? colour : 0);
                }
            }
        }
    }
    return text_width(size, text);
}

void draw_shade(int x, int y, int width, int height)
{
    for (int i = x < 0 ? 0 : x; i < x + width && i < WIDTH; i++) {
        for (int j = y < 0 ? 0 : y; j < y + height && j < HEIGHT; j++) {
            uint16_t *pixel = s_frame + i * HEIGHT + HEIGHT - 1 - j;
            *pixel = mix(*pixel, 0, 18);
        }
    }
}
