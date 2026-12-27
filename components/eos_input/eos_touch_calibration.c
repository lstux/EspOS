/* From the readings of a resistive panel to pixels. No dependency, to be tested on a computer: tests/test_touch.c. */
#include "eos_touch_calibration.h"

#include <stdlib.h>

enum { TOP_LEFT, TOP_RIGHT, BOTTOM_LEFT, BOTTOM_RIGHT };

/*
 * One axis of the screen: readings @a a1 and @a a2 at its start, @a b1 and @a b2 at its end, @a margin pixels from the
 * edges. Extended to the edges. @return false when both sides of the screen disagree
 */
static bool solve_axis(int a1, int a2, int b1, int b2, int margin, int size, int *start, int *end)
{
    const int a = (a1 + a2) / 2, b = (b1 + b2) / 2, span = b - a;
    if (abs(span) < 100 || abs(a1 - a2) > abs(span) / 4 || abs(b1 - b2) > abs(span) / 4) return false;
    const int beyond = span * margin / (size - 1 - 2 * margin);
    *start = a - beyond;
    *end = b + beyond;
    return true;
}

bool eos_touch_solve(const int raw[4][2], int margin, int width, int height, eos_touch_calibration_t *out)
{
    /* The reading that changes the most from left to right */
    int change[2];
    for (int i = 0; i < 2; i++) change[i] = abs(raw[TOP_RIGHT][i] + raw[BOTTOM_RIGHT][i] - raw[TOP_LEFT][i] - raw[BOTTOM_LEFT][i]);
    out->swap = change[1] > change[0];
    const int x = out->swap, y = !out->swap;
    return solve_axis(raw[TOP_LEFT][x], raw[BOTTOM_LEFT][x], raw[TOP_RIGHT][x], raw[BOTTOM_RIGHT][x], margin, width, &out->left, &out->right)
        && solve_axis(raw[TOP_LEFT][y], raw[TOP_RIGHT][y], raw[BOTTOM_LEFT][y], raw[BOTTOM_RIGHT][y], margin, height, &out->top, &out->bottom);
}

static int convert_axis(int raw, int start, int end, int size)
{
    const int span = end - start, scaled = (raw - start) * (size - 1);
    /* Rounded to the closest pixel, whatever the signs */
    const int pixel = (2 * scaled + ((scaled < 0) == (span < 0) ? span : -span)) / (2 * span);
    return pixel < 0 ? 0 : pixel >= size ? size - 1 : pixel;
}

void eos_touch_convert(const eos_touch_calibration_t *c, int raw_x, int raw_y, int width, int height, int *x, int *y)
{
    *x = convert_axis(c->swap ? raw_y : raw_x, c->left, c->right, width);
    *y = convert_axis(c->swap ? raw_x : raw_y, c->top, c->bottom, height);
}
