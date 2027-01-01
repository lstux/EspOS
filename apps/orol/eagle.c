/*
 * Orol, a golden eagle seen from behind: flat shapes, turned with the bank and with wings that beat. Measured in
 * pixels of the picture from the middle of the body, x to the right and y upwards.
 */
#include <math.h>
#include "orol.h"
#include "eos_gfx.h"

static float s_x, s_y, s_cos, s_sin;

/* A point of the eagle, or of its other half with @a side -1 */
static point_t at(float x, float y, float side)
{
    x *= side;
    return (point_t){ s_x + x * s_cos + y * s_sin, s_y - x * s_sin + y * s_cos };
}

static void shape(const float (*p)[2], int count, float side, float lift, uint16_t colour)
{
    point_t points[8];
    for (int i = 0; i < count; i++) {
        /* The further from the body, the more a wing goes up and down with the beat */
        const float far = p[i][0] > 10 ? (p[i][0] - 10) / 66 : 0;
        points[i] = at(p[i][0] * (1 - 0.12f * lift * lift * far), p[i][1] + lift * 26 * far * far, side);
    }
    draw_shape(points, count, colour);
}

void eagle_draw(float x, float y, float bank, float beat)
{
    s_x = x;
    s_y = y;
    s_cos = cosf(bank);
    s_sin = sinf(bank);
    const uint16_t dark = EOS_RGB(52, 34, 24), brown = EOS_RGB(92, 60, 36), light = EOS_RGB(132, 92, 52), gold = EOS_RGB(206, 158, 72), beak = EOS_RGB(244, 190, 40);

    static const float tail[][2] = { { -8, -12 }, { 8, -12 }, { 17, -36 }, { 6, -40 }, { -6, -40 }, { -17, -36 } };
    static const float tail_tip[][2] = { { -17, -36 }, { -6, -34 }, { 6, -34 }, { 17, -36 }, { 6, -40 }, { -6, -40 } };
    shape(tail, 6, 1, 0, brown);
    shape(tail_tip, 6, 1, 0, dark);
    for (float side = -1; side <= 1; side += 2) {
        static const float arm[][2] = { { 5, 9 }, { 34, 14 }, { 54, 9 }, { 50, -5 }, { 26, -13 }, { 5, -11 } };
        static const float cover[][2] = { { 6, 9 }, { 34, 14 }, { 52, 9 }, { 34, 4 }, { 8, 1 } };
        shape(arm, 6, side, beat, brown);
        shape(cover, 5, side, beat, light);
        /* The long feathers at the end, apart like fingers */
        static const float fingers[][3][2] = {
            { { 48, 10 }, { 78, 11 }, { 54, 4 } }, { { 50, 5 }, { 76, 1 }, { 50, -1 } }, { { 48, 0 }, { 70, -9 }, { 45, -6 } },
            { { 42, -5 }, { 58, -16 }, { 36, -10 } },
        };
        for (int f = 0; f < 4; f++) shape(fingers[f], 3, side, beat, dark);
    }
    static const float body[][2] = { { -9, 6 }, { -5, 14 }, { 5, 14 }, { 9, 6 }, { 8, -10 }, { 0, -18 }, { -8, -10 } };
    static const float back[][2] = { { -5, 8 }, { 0, 12 }, { 5, 8 }, { 3, -10 }, { -3, -10 } };
    static const float head[][2] = { { -6, 13 }, { -5, 22 }, { 0, 26 }, { 5, 22 }, { 6, 13 }, { 0, 10 } };
    static const float bill[][2] = { { 3, 22 }, { 9, 20 }, { 4, 18 } };
    shape(body, 7, 1, 0, dark);
    shape(back, 5, 1, 0, brown);
    shape(head, 6, 1, 0, gold);
    shape(bill, 3, 1, 0, beak);
}
