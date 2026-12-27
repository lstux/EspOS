/* Exercises eos_http_get() and eos_jpeg_decode(). Run by tests/test_s3.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eos_app.h"
#include "eos_gfx.h"
#include "eos_http.h"
#include "eos_image.h"
#include "eos_wifi.h"

static int s_calls;

static bool count(size_t received, size_t total, void *ctx)
{
    s_calls++;
    return s_calls < *(int *)ctx;
}

/* download URL [calls of progress before giving up] */
static int download_main(int argc, char **argv)
{
    if (argc < 2) return 1;
    int limit = argc > 2 ? atoi(argv[2]) : 1000000;
    s_calls = 0;
    uint8_t *data;
    size_t size;
    const eos_http_options_t options = { .progress = count, .ctx = &limit, .max_size = 100000 };
    const esp_err_t err = eos_http_get(argv[1], &options, &data, &size);
    unsigned sum = 0;
    for (size_t i = 0; i < size; i++) sum = sum * 31 + data[i];
    printf("%s, %u bytes, sum %08x\n", esp_err_to_name(err), (unsigned)size, sum);
    if (err == ESP_OK && size > 2 && data[0] == 0xFF && data[1] == 0xD8) {
        eos_color_t *pixels;
        int width, height;
        const esp_err_t result = eos_jpeg_decode(data, size, 0, 0, &pixels, &width, &height);
        printf("image: %s, %dx%d", esp_err_to_name(result), width, height);
        if (result == ESP_OK) printf(", first %04x, last %04x", pixels[0], pixels[width * height - 1]);
        printf("\n");
        free(pixels);
    }
    free(data);
    return 0;
}

EOS_APP(download_main)
