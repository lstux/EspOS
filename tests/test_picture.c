/* Host test of what the picture viewer does with pixels. */
#include "eos_paint.h"
#include "eos_picture.h"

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

int main(void)
{
    /* A BMP written by the paint app comes back the same */
    uint16_t drawing[5 * 3];
    for (int i = 0; i < 15; i++) drawing[i] = (uint16_t)(i * 4099);
    const eos_paint_t paint = { drawing, 5, 3 };
    uint8_t file[200];
    const size_t size = eos_paint_bmp_size(5, 3);
    eos_paint_bmp_header(file, 5, 3);
    size_t at = EOS_PAINT_BMP_HEADER;
    for (int y = 2; y >= 0; y--) at += eos_paint_bmp_row(&paint, y, file + at);
    uint16_t *pixels;
    int w, h;
    check("decodes", eos_picture_bmp_decode(file, size, &pixels, &w, &h), 0);
    check("width", w, 5);
    check("height", h, 3);
    check("same pixels", memcmp(pixels, drawing, sizeof(drawing)), 0);
    free(pixels);
    check("cut file", eos_picture_bmp_decode(file, size - 1, &pixels, &w, &h), -1);
    check("not a BMP", eos_picture_bmp_decode((const uint8_t *)"hello", 5, &pixels, &w, &h), -1);
    file[18] = 0xFF; file[19] = 0xFF; file[20] = 0xFF; file[21] = 0x7F;
    check("absurd width", eos_picture_bmp_decode(file, size, &pixels, &w, &h), -1);

    /* EXIF: little and big endian */
    const uint8_t little[] = { 0xFF, 0xD8, 0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0,
                               1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD9 };
    const uint8_t big[] = { 0xFF, 0xD8, 0xFF, 0xE1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8,
                            0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1, 0, 8, 0, 0, 0, 0, 0, 0, 0xFF, 0xD9 };
    check("orientation, little endian", eos_picture_exif_orientation(little, sizeof(little)), 6);
    check("orientation, big endian", eos_picture_exif_orientation(big, sizeof(big)), 8);
    check("no EXIF", eos_picture_exif_orientation((const uint8_t *)"\xFF\xD8\xFF\xDA\0\2", 6), 1);
    for (size_t n = 0; n < sizeof(little); n++) eos_picture_exif_orientation(little, n);      /* cut anywhere: no overflow */
    check("cut EXIF: no crash", 1, 1);

    /* Fitting: a 2 x 1 picture, red then blue */
    const uint16_t two[] = { 0xF800, 0x001F };
    uint16_t out[4 * 4];
    eos_picture_fit(two, 2, 1, 1, out, 4, 1);
    check("not enlarged, centred: left is black", out[0], 0);
    check("red", out[1], 0xF800);
    check("blue", out[2], 0x001F);
    eos_picture_fit(two, 2, 1, 3, out, 2, 1);
    check("turned upside down", out[0], 0x001F);
    eos_picture_fit(two, 2, 1, 6, out, 1, 2);
    check("quarter turn clockwise: red on top", out[0], 0xF800);
    check("blue below", out[1], 0x001F);
    eos_picture_fit(two, 2, 1, 8, out, 1, 2);
    check("quarter turn the other way: blue on top", out[0], 0x001F);
    const uint16_t white[8 * 8] = { [0 ... 63] = 0xFFFF };
    eos_picture_fit(white, 8, 8, 1, out, 4, 4);
    check("smaller: still white", out[0] == 0xFFFF && out[15] == 0xFFFF, 1);
    eos_picture_fit(white, 8, 8, 1, out, 4, 2);
    check("wide frame: black beside", out[0] == 0 && out[1] == 0xFFFF && out[2] == 0xFFFF && out[3] == 0, 1);

    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
