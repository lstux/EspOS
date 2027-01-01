/* What the picture viewer does with pixels, without the interface, for the tests. Pixels are RGB565, line by line. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/** Uncompressed 24 or 32 bits BMP. @return 0 on success, with *pixels to free(). -1 for another kind or a damaged file. */
int eos_picture_bmp_decode(const uint8_t *data, size_t size, uint16_t **pixels, int *width, int *height);

/** How a JPEG from a camera asks to be turned: the EXIF orientation, 1 to 8. 1 (as it is) when the file says nothing. */
int eos_picture_exif_orientation(const uint8_t *jpeg, size_t size);

/**
 * Draws the picture in the middle of @a out, turned as @a orientation asks, made smaller when it doesn't fit (never
 * larger), on black.
 */
void eos_picture_fit(const uint16_t *pixels, int width, int height, int orientation, uint16_t *out, int out_width, int out_height);
