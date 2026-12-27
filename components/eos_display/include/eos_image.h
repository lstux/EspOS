#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "eos_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decodes a JPEG image, for eos_gfx_bitmap(). Works without a display.
 *
 * Only "baseline" images: a progressive one gives ESP_ERR_NOT_SUPPORTED.
 *
 * @param max_width, max_height a larger image is divided by 2, 4 or 8 to fit. 0: no limit
 * @param[out] pixels to free(), NULL on failure
 * @return ESP_ERR_INVALID_ARG when it isn't a valid image, ESP_ERR_INVALID_SIZE when it is too large even divided by 8
 */
esp_err_t eos_jpeg_decode(const uint8_t *data, size_t size, int max_width, int max_height,
                          eos_color_t **pixels, int *width, int *height);

#ifdef __cplusplus
}
#endif
