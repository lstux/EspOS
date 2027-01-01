/* Host test of the drawing board of the paint app. */
#include "eos_paint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failed;

static void check(const char *what, long got, long expected)
{
    printf("%s  %s\n", got == expected ? "ok  " : "FAIL", what);
    if (got != expected) printf("      %ld instead of %ld\n", got, expected);
    s_failed += got != expected;
}

static int count(const eos_paint_t *p, uint16_t color)
{
    int n = 0;
    for (int i = 0; i < p->width * p->height; i++) n += p->pixels[i] == color;
    return n;
}

int main(void)
{
    enum { W = 40, H = 30 };
    uint16_t pixels[W * H];
    const eos_paint_t paint = { pixels, W, H };
    const uint16_t white = eos_paint_rgb565(255, 255, 255), black = 0, red = eos_paint_rgb565(255, 0, 0);

    check("white is 0xFFFF", white, 0xFFFF);
    eos_paint_fill(&paint, white);
    check("fill", count(&paint, white), W * H);

    eos_paint_rect_t r = eos_paint_line(&paint, 10, 10, 10, 10, 1, black);
    check("one pixel", count(&paint, black), 1);
    check("its place", pixels[10 * W + 10], black);
    check("rect of a point", r.x1 == 10 && r.y1 == 10 && r.x2 == 10 && r.y2 == 10, 1);

    eos_paint_fill(&paint, white);
    r = eos_paint_line(&paint, 5, 15, 30, 15, 1, red);
    check("horizontal line, 1 pixel", count(&paint, red), 26);
    check("its rect", r.x1 == 5 && r.x2 == 30 && r.y1 == 15 && r.y2 == 15, 1);

    eos_paint_fill(&paint, white);
    eos_paint_line(&paint, 5, 5, 30, 20, 1, red);
    check("diagonal: no gap in x", count(&paint, red) >= 26, 1);
    for (int x = 5; x <= 30; x++) {
        int found = 0;
        for (int y = 0; y < H; y++) found |= pixels[y * W + x] == red;
        if (!found) { check("diagonal has a pixel in every column", x, -1); break; }
    }

    eos_paint_fill(&paint, white);
    eos_paint_line(&paint, 20, 15, 20, 15, 9, black);
    const int disc = count(&paint, black);
    check("disc of 9 is about pi * 4.5^2", disc >= 55 && disc <= 75, 1);
    check("disc is round: the centre", pixels[15 * W + 20], black);
    check("disc is round: the corner is not", pixels[11 * W + 16], white);

    eos_paint_fill(&paint, white);
    r = eos_paint_line(&paint, -20, -20, -10, -10, 5, black);
    check("outside: nothing drawn", count(&paint, black), 0);
    check("outside: empty rect", r.x2 < r.x1, 1);
    r = eos_paint_line(&paint, -5, 15, 5, 15, 5, black);
    check("partly outside: drawn", count(&paint, black) > 0, 1);
    check("partly outside: rect inside the image", r.x1 >= 0 && r.x2 < W && r.y1 >= 0 && r.y2 < H, 1);
    eos_paint_line(&paint, 35, 25, 60, 50, 7, black);
    check("edge: no crash", 1, 1);

    eos_paint_fill(&paint, white);
    const int before = count(&paint, white);
    eos_paint_line(&paint, 10, 10, 30, 10, 6, black);
    check("a thick line draws more", count(&paint, white) < before - 6 * 20 + 20, 1);

    /* BMP */
    check("row size is a multiple of 4", eos_paint_bmp_row_size(W) % 4, 0);
    check("row size of 40", eos_paint_bmp_row_size(W), 120);
    check("row size of 5", eos_paint_bmp_row_size(5), 16);
    check("file size", eos_paint_bmp_size(W, H), 54 + 120 * 30);
    uint8_t header[EOS_PAINT_BMP_HEADER];
    eos_paint_bmp_header(header, W, H);
    check("BM", header[0] == 'B' && header[1] == 'M', 1);
    check("size in the header", header[2] | header[3] << 8 | header[4] << 16, 54 + 120 * 30);
    check("width in the header", header[18], W);
    check("height in the header", header[22], H);
    check("24 bits", header[28], 24);

    eos_paint_fill(&paint, white);
    pixels[0] = red;
    uint8_t row[128];
    const size_t size = eos_paint_bmp_row(&paint, 0, row);
    check("row returns its size", size, 120);
    check("red pixel is B G R", row[0] == 0 && row[1] == 0 && row[2] == 255, 1);
    check("white pixel is white", row[3] == 255 && row[4] == 255 && row[5] == 255, 1);
    uint16_t small[5] = { white, white, white, white, white };
    const eos_paint_t narrow = { small, 5, 1 };
    memset(row, 0xAA, sizeof(row));
    check("narrow row size", eos_paint_bmp_row(&narrow, 0, row), 16);
    check("padding is zero", row[15], 0);

    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
