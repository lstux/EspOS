#include "eos_art.h"

#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define STBI_MALLOC(size) heap_caps_malloc(size, MALLOC_CAP_SPIRAM)
#define STBI_REALLOC(data, size) heap_caps_realloc(data, size, MALLOC_CAP_SPIRAM)
#define STBI_FREE(data) heap_caps_free(data)
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_SIMD
#define STBI_MAX_DIMENSIONS EOS_ART_LARGEST
#include "stb_image.h"

int eos_art_thumbnail(const uint8_t *data, size_t size, int side, uint16_t *out)
{
    int width, height, channels;
    if (side <= 0 || size > 0x7FFFFFFF) return -1;
    uint8_t *pixels = stbi_load_from_memory(data, (int)size, &width, &height, &channels, 4);
    if (!pixels) return -1;
    const int longest = width > height ? width : height;
    int w = (int)((int64_t)width * side / longest), h = (int)((int64_t)height * side / longest);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    memset(out, 0xFF, (size_t)side * side * sizeof(*out));
    for (int y = 0; y < h; y++) {
        const int y0 = (int)((int64_t)y * height / h);
        int y1 = (int)((int64_t)(y + 1) * height / h);
        if (y1 <= y0) y1 = y0 + 1;
        uint16_t *line = out + (size_t)((side - h) / 2 + y) * side + (side - w) / 2;
        for (int x = 0; x < w; x++) {
            const int x0 = (int)((int64_t)x * width / w);
            int x1 = (int)((int64_t)(x + 1) * width / w);
            if (x1 <= x0) x1 = x0 + 1;
            /* The average of all that this pixel stands for, each point first laid on white */
            uint32_t r = 0, g = 0, b = 0;
            for (int j = y0; j < y1; j++) {
                const uint8_t *p = pixels + 4 * ((size_t)j * width + x0);
                for (int i = x0; i < x1; i++, p += 4) {
                    r += (p[0] * p[3] + 255 * (255 - p[3])) / 255;
                    g += (p[1] * p[3] + 255 * (255 - p[3])) / 255;
                    b += (p[2] * p[3] + 255 * (255 - p[3])) / 255;
                }
            }
            const uint32_t n = (uint32_t)(x1 - x0) * (y1 - y0);
            line[x] = (uint16_t)((r / n >> 3) << 11 | (g / n >> 2) << 5 | b / n >> 3);
        }
    }
    stbi_image_free(pixels);
    return 0;
}
