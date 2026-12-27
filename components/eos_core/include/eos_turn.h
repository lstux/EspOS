#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

/**
 * How the image sits on a panel that has its own frame of pixels in memory, and that cannot turn it itself.
 * The display uses it to write pixels, and the touch screen to read positions, so that both always agree.
 */
typedef struct {
    int width, height;          /* of the image */
    bool quarter;               /* the panel's lines are the image's columns */
    bool flipped;               /* upside down, for a board mounted the other way round */
} eos_turn_t;

/** From the panel's own position to the image's. @return false when it is outside. */
bool eos_turn_from_panel(const eos_turn_t *turn, int panel_x, int panel_y, int *x, int *y);
/**
 * Copies a rectangle of the image into the panel's frame. It must be inside the image.
 * @param first, count  the part of the frame, in pixels, that holds everything that changed
 */
void eos_turn_copy(const eos_turn_t *turn, uint16_t *frame, int x, int y, int width, int height, const uint16_t *pixels,
                   size_t *first, size_t *count);

/** The board's, for the orientation it started with */
const eos_turn_t *eos_turn_board(void);
/** Upside down, as the user chose. Saved. */
bool eos_turn_flipped(void);
esp_err_t eos_turn_set_flipped(bool flipped);
