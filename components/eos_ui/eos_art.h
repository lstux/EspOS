/* Station icons and podcast covers: from the file as received to a thumbnail. No interface, for the tests. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define EOS_ART_LARGEST 3000        /* pixels a side: more is refused, for the memory that decoding takes */

/**
 * Draws a JPEG (progressive too), PNG or GIF in a square of @a side pixels of RGB565, made larger or smaller to fill
 * it without changing its shape, on white, which also shows through what is transparent.
 * @return 0 on success, -1 for another kind, a damaged file or one too large
 */
int eos_art_thumbnail(const uint8_t *data, size_t size, int side, uint16_t *out);
