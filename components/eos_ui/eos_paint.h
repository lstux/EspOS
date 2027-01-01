/* The drawing board of the paint app, without the interface, for the tests: brush strokes on an RGB565 image, and the BMP file. */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t *pixels;               /* line by line, width * height */
    int width, height;
} eos_paint_t;

/** The part that changed, for redrawing. Empty (x2 < x1) when the brush left the image. */
typedef struct { int x1, y1, x2, y2; } eos_paint_rect_t;

uint16_t eos_paint_rgb565(uint8_t red, uint8_t green, uint8_t blue);
void eos_paint_fill(const eos_paint_t *paint, uint16_t color);
/** A round brush of @a diameter pixels, from one point to the next. The points can be outside the image. */
eos_paint_rect_t eos_paint_line(const eos_paint_t *paint, int x1, int y1, int x2, int y2, int diameter, uint16_t color);

/* BMP, 24 bits, the lines from the bottom. Its header, then the lines one by one, from the last to the first. */
#define EOS_PAINT_BMP_HEADER 54
size_t eos_paint_bmp_size(int width, int height);
void eos_paint_bmp_header(uint8_t *out, int width, int height);
/** @param out room for eos_paint_bmp_row_size() bytes. @return that size: 3 bytes a pixel, to a multiple of 4. */
size_t eos_paint_bmp_row(const eos_paint_t *paint, int y, uint8_t *out);
size_t eos_paint_bmp_row_size(int width);
