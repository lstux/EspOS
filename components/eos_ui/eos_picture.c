#include "eos_picture.h"

#include <stdlib.h>
#include <string.h>

#define MOST_SIDE 8192

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }

static uint16_t rgb565(unsigned r, unsigned g, unsigned b) { return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }

int eos_picture_bmp_decode(const uint8_t *data, size_t size, uint16_t **pixels, int *width, int *height)
{
    *pixels = NULL;
    *width = *height = 0;
    if (size < 54 || data[0] != 'B' || data[1] != 'M' || le32(data + 14) < 40) return -1;
    const uint32_t start = le32(data + 10), compression = le32(data + 30);
    const int32_t w = (int32_t)le32(data + 18), raw_h = (int32_t)le32(data + 22);
    const int bits = le16(data + 28);
    /* 3: bit fields, which for 32 bits is the usual order in practice */
    if ((bits != 24 && bits != 32) || (compression != 0 && !(compression == 3 && bits == 32))) return -1;
    if (w <= 0 || w > MOST_SIDE || raw_h == 0 || raw_h > MOST_SIDE || raw_h < -MOST_SIDE) return -1;
    const int h = raw_h < 0 ? -raw_h : raw_h;
    const size_t row = ((size_t)w * (bits / 8) + 3) & ~(size_t)3;
    if (start > size || row * h > size - start) return -1;
    uint16_t *out = malloc((size_t)w * h * sizeof(*out));
    if (!out) return -1;
    for (int y = 0; y < h; y++) {
        /* Positive height: the lines are stored from the bottom */
        const uint8_t *in = data + start + row * (raw_h > 0 ? h - 1 - y : y);
        for (int x = 0; x < w; x++, in += bits / 8) out[(size_t)y * w + x] = rgb565(in[2], in[1], in[0]);
    }
    *pixels = out;
    *width = w;
    *height = h;
    return 0;
}

/* ---- EXIF ---- */

static unsigned read16(const uint8_t *p, int little) { return little ? p[0] | p[1] << 8 : p[0] << 8 | p[1]; }
static uint32_t read32(const uint8_t *p, int little)
{
    return little ? le32(p) : (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

/* The TIFF structure inside the EXIF block: its first directory has the orientation, tag 0x0112 */
static int tiff_orientation(const uint8_t *tiff, size_t size)
{
    if (size < 8 || (memcmp(tiff, "II", 2) && memcmp(tiff, "MM", 2))) return 1;
    const int little = tiff[0] == 'I';
    const uint32_t directory = read32(tiff + 4, little);
    if (directory > size - 2) return 1;
    const unsigned count = read16(tiff + directory, little);
    for (unsigned i = 0; i < count; i++) {
        const size_t entry = (size_t)directory + 2 + 12 * i;
        if (entry + 12 > size) break;
        if (read16(tiff + entry, little) == 0x0112) {
            const unsigned value = read16(tiff + entry + 8, little);
            return value >= 1 && value <= 8 ? (int)value : 1;
        }
    }
    return 1;
}

int eos_picture_exif_orientation(const uint8_t *jpeg, size_t size)
{
    if (size < 4 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) return 1;
    for (size_t at = 2; at + 4 <= size && jpeg[at] == 0xFF;) {
        const uint8_t marker = jpeg[at + 1];
        if (marker == 0xDA) break;          /* the picture itself starts: no more blocks before it */
        const size_t length = (size_t)jpeg[at + 2] << 8 | jpeg[at + 3];
        if (length < 2 || at + 2 + length > size) break;
        if (marker == 0xE1 && length >= 8 && memcmp(jpeg + at + 4, "Exif\0\0", 6) == 0) {
            return tiff_orientation(jpeg + at + 10, length - 8);
        }
        at += 2 + length;
    }
    return 1;
}

/* ---- Fitting ---- */

/* The pixel at (x, y) of the turned picture */
static uint16_t turned(const uint16_t *pixels, int w, int h, int orientation, int x, int y)
{
    int sx = x, sy = y;
    switch (orientation) {
        case 2: sx = w - 1 - x; break;
        case 3: sx = w - 1 - x; sy = h - 1 - y; break;
        case 4: sy = h - 1 - y; break;
        case 5: sx = y; sy = x; break;
        case 6: sx = y; sy = h - 1 - x; break;
        case 7: sx = w - 1 - y; sy = h - 1 - x; break;
        case 8: sx = w - 1 - y; sy = x; break;
        default: break;
    }
    return pixels[(size_t)sy * w + sx];
}

void eos_picture_fit(const uint16_t *pixels, int width, int height, int orientation, uint16_t *out, int out_width, int out_height)
{
    memset(out, 0, (size_t)out_width * out_height * sizeof(*out));
    const int sideways = orientation >= 5;
    const int w = sideways ? height : width, h = sideways ? width : height;
    if (w <= 0 || h <= 0 || out_width <= 0 || out_height <= 0) return;
    int fit_w = w, fit_h = h;
    if (fit_w > out_width) {
        fit_h = (int)((int64_t)fit_h * out_width / fit_w);
        fit_w = out_width;
    }
    if (fit_h > out_height) {
        fit_w = (int)((int64_t)fit_w * out_height / fit_h);
        fit_h = out_height;
    }
    if (fit_w < 1) fit_w = 1;
    if (fit_h < 1) fit_h = 1;
    const int left = (out_width - fit_w) / 2, top = (out_height - fit_h) / 2;
    for (int y = 0; y < fit_h; y++) {
        uint16_t *line = out + (size_t)(top + y) * out_width + left;
        const int y0 = (int)((int64_t)y * h / fit_h), y1 = (int)((int64_t)(y + 1) * h / fit_h);
        for (int x = 0; x < fit_w; x++) {
            const int x0 = (int)((int64_t)x * w / fit_w), x1 = (int)((int64_t)(x + 1) * w / fit_w);
            /* The average of up to 3 x 3 points of the part that this pixel stands for: smooth enough, and quick */
            const int nx = x1 - x0 > 2 ? 3 : x1 - x0 > 1 ? 2 : 1, ny = y1 - y0 > 2 ? 3 : y1 - y0 > 1 ? 2 : 1;
            unsigned r = 0, g = 0, b = 0;
            for (int j = 0; j < ny; j++) {
                for (int i = 0; i < nx; i++) {
                    const uint16_t p = turned(pixels, width, height, orientation, x0 + (x1 - x0) * i / nx, y0 + (y1 - y0) * j / ny);
                    r += p >> 11;
                    g += (p >> 5) & 63;
                    b += p & 31;
                }
            }
            const unsigned n = nx * ny;
            line[x] = (uint16_t)((r / n) << 11 | (g / n) << 5 | b / n);
        }
    }
}
