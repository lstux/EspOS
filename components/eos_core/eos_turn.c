#include "eos_turn.h"

#include <string.h>

static int panel_width(const eos_turn_t *turn) { return turn->portrait ? turn->height : turn->width; }

bool eos_turn_from_panel(const eos_turn_t *turn, int panel_x, int panel_y, int *x, int *y)
{
    if (turn->flipped) {
        const int panel_height = turn->portrait ? turn->width : turn->height;
        panel_x = panel_width(turn) - 1 - panel_x;
        panel_y = panel_height - 1 - panel_y;
    }
    *x = turn->portrait ? panel_y : panel_x;
    *y = turn->portrait ? turn->height - 1 - panel_x : panel_y;
    return *x >= 0 && *x < turn->width && *y >= 0 && *y < turn->height;
}

void eos_turn_copy(const eos_turn_t *turn, uint16_t *frame, int x, int y, int width, int height, const uint16_t *pixels,
                   size_t *first, size_t *count)
{
    const int stride = panel_width(turn);
    /* Where the first pixel goes, then how far its neighbours to the right and below are */
    ptrdiff_t start = turn->portrait ? (ptrdiff_t)x * stride + turn->height - 1 - y : (ptrdiff_t)y * stride + x;
    ptrdiff_t right = turn->portrait ? stride : 1;
    ptrdiff_t below = turn->portrait ? -1 : stride;
    if (turn->flipped) {
        start = (ptrdiff_t)turn->width * turn->height - 1 - start;
        right = -right;
        below = -below;
    }
    const ptrdiff_t last = start + (width - 1) * right + (height - 1) * below;
    if (right == 1) {
        for (int row = 0; row < height; row++) memcpy(frame + start + row * below, pixels + row * width, width * sizeof(*pixels));
    } else if (turn->portrait) {
        /* Along the panel's lines, because its memory is slow anywhere else than next to the last access */
        for (int column = 0; column < width; column++) {
            uint16_t *out = frame + start + column * right;
            const uint16_t *in = pixels + column;
            for (int row = 0; row < height; row++, out += below, in += width) *out = *in;
        }
    } else {
        for (int row = 0; row < height; row++) {
            uint16_t *out = frame + start + row * below;
            const uint16_t *in = pixels + row * width;
            for (int column = 0; column < width; column++) *out-- = *in++;
        }
    }
    /* The corners of the rectangle that are the lowest and the highest in memory */
    const ptrdiff_t corners[] = { start, start + (width - 1) * right, start + (height - 1) * below, last };
    ptrdiff_t low = start, high = start;
    for (int i = 1; i < 4; i++) {
        if (corners[i] < low) low = corners[i];
        if (corners[i] > high) high = corners[i];
    }
    *first = low;
    *count = high - low + 1;
}
