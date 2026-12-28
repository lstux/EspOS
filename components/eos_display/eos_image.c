#include "eos_image.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "sdkconfig.h"

/* The decoder is in the ROM of these chips */
#if CONFIG_IDF_TARGET_ESP32
#include "esp32/rom/tjpgd.h"
#define HAS_DECODER 1
#elif CONFIG_IDF_TARGET_ESP32S3
#include "esp32s3/rom/tjpgd.h"
#define HAS_DECODER 1
#elif CONFIG_LV_USE_TJPGD
/* A later version of the same decoder, that comes with LVGL. It gives blue first. */
#include "src/libs/tjpgd/tjpgd.h"
#define HAS_DECODER 1
#define BLUE_FIRST 1
typedef uint8_t BYTE;
#endif

#if HAS_DECODER
/* What TJpgDec asks for */
#if BLUE_FIRST
#define WORK_SIZE 3500
#else
#define WORK_SIZE 3100
#endif
#define MAX_SCALE 3

typedef struct {
    const uint8_t *data;
    size_t size, position;
    eos_color_t *pixels;
    int width, height;
} image_t;

#if BLUE_FIRST
typedef size_t input_size_t;
typedef int output_result_t;
#else
typedef UINT input_size_t, output_result_t;
#endif

static input_size_t read_input(JDEC *decoder, BYTE *out, input_size_t count)
{
    image_t *image = decoder->device;
    const size_t left = image->size - image->position;
    if (count > left) count = left;
    if (out) memcpy(out, image->data + image->position, count);
    image->position += count;
    return count;
}

static output_result_t write_block(JDEC *decoder, void *block, JRECT *area)
{
    image_t *image = decoder->device;
    const uint8_t *rgb = block;
    for (int y = area->top; y <= area->bottom; y++) {
        for (int x = area->left; x <= area->right; x++, rgb += 3) {
            if (x < image->width && y < image->height) {
#if BLUE_FIRST
                image->pixels[y * image->width + x] = EOS_RGB(rgb[2], rgb[1], rgb[0]);
#else
                image->pixels[y * image->width + x] = EOS_RGB(rgb[0], rgb[1], rgb[2]);
#endif
            }
        }
    }
    return 1;
}

static esp_err_t to_error(JRESULT result)
{
    switch (result) {
        case JDR_OK: return ESP_OK;
        case JDR_MEM1: case JDR_MEM2: return ESP_ERR_NO_MEM;
        case JDR_FMT2: case JDR_FMT3: return ESP_ERR_NOT_SUPPORTED;
        default: return ESP_ERR_INVALID_ARG;
    }
}

esp_err_t eos_jpeg_decode(const uint8_t *data, size_t size, int max_width, int max_height,
                          eos_color_t **pixels, int *width, int *height)
{
    *pixels = NULL;
    *width = *height = 0;
    struct { JDEC decoder; uint8_t work[WORK_SIZE] __attribute__((aligned(4))); } *state = malloc(sizeof(*state));
    if (!state) return ESP_ERR_NO_MEM;
    image_t image = { .data = data, .size = size };
    esp_err_t err = to_error(jd_prepare(&state->decoder, read_input, state->work, WORK_SIZE, &image));
    if (err == ESP_OK) {
        int scale = 0;
        while (scale <= MAX_SCALE && ((max_width > 0 && (int)(state->decoder.width >> scale) > max_width)
                                      || (max_height > 0 && (int)(state->decoder.height >> scale) > max_height))) scale++;
        image.width = state->decoder.width >> scale;
        image.height = state->decoder.height >> scale;
        if (scale > MAX_SCALE || !image.width || !image.height) err = ESP_ERR_INVALID_SIZE;
        else if (!(image.pixels = calloc((size_t)image.width * image.height, sizeof(eos_color_t)))) err = ESP_ERR_NO_MEM;
        else err = to_error(jd_decomp(&state->decoder, write_block, scale));
    }
    free(state);
    if (err != ESP_OK) {
        free(image.pixels);
        return err;
    }
    *pixels = image.pixels;
    *width = image.width;
    *height = image.height;
    return ESP_OK;
}
#else
esp_err_t eos_jpeg_decode(const uint8_t *data, size_t size, int max_width, int max_height,
                          eos_color_t **pixels, int *width, int *height)
{
    *pixels = NULL;
    *width = *height = 0;
    return ESP_ERR_NOT_SUPPORTED;
}
#endif
