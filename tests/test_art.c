/* Host test of the thumbnails of station icons and podcast covers. */
#include "eos_art.h"

#include <stdio.h>
#include <stdlib.h>

static int s_failed;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

/* 4 x 2: red on the left, transparent on the right */
static const uint8_t s_png[] = { 0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x7f, 0xa8, 0x7d, 0x63, 0x00, 0x00, 0x00, 0x14, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x84, 0xc1, 0x08, 0x4a, 0xa1, 0x08, 0x00, 0x00, 0xd9, 0x48, 0x0b, 0xf5, 0x2a, 0xd2, 0x06, 0x30, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82 };

int main(int argc, char **argv)
{
    uint16_t small[2 * 2], large[8 * 8];
    check("reduced", eos_art_thumbnail(s_png, sizeof(s_png), 2, small) == 0);
    check("white above it", small[0] == 0xF800 || small[0] == 0xFFFF);
    check("enlarged", eos_art_thumbnail(s_png, sizeof(s_png), 8, large) == 0);
    check("white above and below", large[0] == 0xFFFF && large[8 * 8 - 1] == 0xFFFF && large[8 + 1] == 0xFFFF);
    check("red on the left", large[3 * 8] == 0xF800 && large[4 * 8 + 3] == 0xF800);
    check("transparent becomes white", large[3 * 8 + 4] == 0xFFFF);
    check("cut short", eos_art_thumbnail(s_png, 20, 8, large) != 0);
    check("not a picture", eos_art_thumbnail((const uint8_t *)"<svg></svg>", 11, 8, large) != 0);
    /* Any picture given on the command line, to try the decoder on real ones */
    for (int i = 1; i < argc; i++) {
        FILE *file = fopen(argv[i], "rb");
        static uint8_t data[4 * 1024 * 1024];
        const size_t size = file ? fread(data, 1, sizeof(data), file) : 0;
        if (file) fclose(file);
        uint16_t out[64 * 64];
        check(argv[i], eos_art_thumbnail(data, size, 64, out) == 0);
    }
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
