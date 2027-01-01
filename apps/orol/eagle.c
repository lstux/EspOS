/*
 * Orol, a golden eagle seen from behind: flat shapes, turned with the bank and with wings that beat. Measured in
 * pixels of the picture from the middle of the body, x to the right and y upwards.
 */
#include <math.h>
#include <stddef.h>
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
    draw_shape(points, count, colour, NULL);
}

static point_t s_tips[2];

void eagle_tips(point_t *left, point_t *right)
{
    *left = s_tips[0];
    *right = s_tips[1];
}

/* Lit from one side: lighter there, darker on the other */
static uint16_t lit(int r, int g, int b, float light)
{
    const float k = 1 + 0.28f * light;
    const int red = (int)(r * k), green = (int)(g * k), blue = (int)(b * k);
    return EOS_RGB(red > 255 ? 255 : red, green > 255 ? 255 : green, blue > 255 ? 255 : blue);
}

void eagle_draw(float x, float y, float bank, float beat, float sun)
{
    s_x = x;
    s_y = y;
    s_cos = cosf(bank);
    s_sin = sinf(bank);
    const uint16_t dark = EOS_RGB(52, 34, 24), brown = EOS_RGB(92, 60, 36), gold = EOS_RGB(206, 158, 72), beak = EOS_RGB(244, 190, 40);

    static const float tail[][2] = { { -8, -12 }, { 8, -12 }, { 17, -36 }, { 6, -40 }, { -6, -40 }, { -17, -36 } };
    shape(tail, 6, 1, 0, brown);
    /* The tail's feathers, one dark, one less, and their ends */
    for (int i = -2; i <= 2; i++) {
        const float feather[][2] = { { i * 2.5f - 1.2f, -16 }, { i * 2.5f + 1.2f, -16 }, { i * 6.6f + 3, -38 }, { i * 6.6f, -43 }, { i * 6.6f - 3, -38 } };
        shape(feather, 5, 1, 0, i & 1 ? brown : dark);
    }
    for (float side = -1; side <= 1; side += 2) {
        static const float arm[][2] = { { 5, 9 }, { 34, 14 }, { 54, 9 }, { 50, -5 }, { 26, -13 }, { 5, -11 } };
        static const float cover[][2] = { { 6, 9 }, { 34, 14 }, { 52, 9 }, { 34, 4 }, { 8, 1 } };
        static const float edge[][2] = { { 6, 9 }, { 34, 14 }, { 52, 10 }, { 34, 11 }, { 8, 7 } };
        const float light = side * sun;
        shape(arm, 6, side, beat, lit(92, 60, 36, light));
        /* The flight feathers behind, one by one */
        for (int f = 0; f < 6; f++) {
            const float x0 = 10 + f * 7, y0 = -9 - (f < 3 ? f : 5 - f) * 1.5f;
            const float feather[][2] = { { x0, y0 + 7 }, { x0 + 7, y0 + 8 }, { x0 + 7.5f, y0 - 5 }, { x0 + 4, y0 - 8 } };
            shape(feather, 4, side, beat, f & 1 ? lit(70, 45, 28, light) : lit(58, 38, 24, light));
        }
        shape(cover, 5, side, beat, lit(132, 92, 52, light));
        shape(edge, 5, side, beat, lit(176, 132, 76, light));
        /* The long feathers at the end, apart like fingers */
        static const float fingers[][3][2] = {
            { { 48, 10 }, { 80, 12 }, { 54, 4 } }, { { 50, 5 }, { 79, 2 }, { 50, -1 } }, { { 48, 0 }, { 73, -8 }, { 45, -6 } },
            { { 42, -5 }, { 63, -16 }, { 38, -10 } }, { { 38, -9 }, { 52, -21 }, { 32, -12 } },
        };
        for (int f = 0; f < 5; f++) shape(fingers[f], 3, side, beat, f & 1 ? lit(40, 27, 20, light) : dark);
        s_tips[side > 0] = at(80 * (1 - 0.12f * beat * beat), 12 + beat * 26, side);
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
