#pragma once
#include <stdbool.h>

/** What a resistive panel measures at the edges of the screen */
typedef struct {
    bool swap;                  /* its first axis goes along the height of the screen */
    int left, right, top, bottom;
} eos_touch_calibration_t;

/** See eos_touch_calibrate(). @return false when the readings don't make a rectangle */
bool eos_touch_solve(const int raw[4][2], int margin, int width, int height, eos_touch_calibration_t *out);
/** From readings to pixels, kept inside the screen */
void eos_touch_convert(const eos_touch_calibration_t *calibration, int raw_x, int raw_y, int width, int height, int *x, int *y);
