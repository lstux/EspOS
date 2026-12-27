/*
 * Checks the calibration of resistive touch screens. Runs on a computer:
 *     cc -Wall -Wextra -fsanitize=address,undefined -I components/eos_input \
 *         tests/test_touch.c components/eos_input/eos_touch_calibration.c -o /tmp/test_touch && /tmp/test_touch
 */
#include "eos_touch_calibration.h"

#include <stdio.h>
#include <stdlib.h>

#define WIDTH 320
#define HEIGHT 240
#define MARGIN 20

static int s_failed;

static void check(const char *name, int good)
{
    printf("%s  %s\n", good ? "ok  " : "FAIL", name);
    s_failed += !good;
}

/* A panel mounted in one of the 8 possible ways */
static void measure(int way, int x, int y, int raw[2])
{
    const int across = way & 1 ? 3860 - x * 11 : 280 + x * 11, down = way & 2 ? 3800 - y * 14 : 340 + y * 14;
    raw[0] = way & 4 ? down : across;
    raw[1] = way & 4 ? across : down;
}

static int follows(int way, int noise)
{
    static const int corners[4][2] = {
        { MARGIN, MARGIN }, { WIDTH - 1 - MARGIN, MARGIN }, { MARGIN, HEIGHT - 1 - MARGIN }, { WIDTH - 1 - MARGIN, HEIGHT - 1 - MARGIN },
    };
    int raw[4][2];
    for (int i = 0; i < 4; i++) {
        measure(way, corners[i][0], corners[i][1], raw[i]);
        for (int j = 0; j < 2; j++) raw[i][j] += i == 0 || i == 3 ? noise : -noise;
    }
    eos_touch_calibration_t calibration;
    if (!eos_touch_solve(raw, MARGIN, WIDTH, HEIGHT, &calibration)) return 0;
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            int one[2], got_x, got_y;
            measure(way, x, y, one);
            eos_touch_convert(&calibration, one[0], one[1], WIDTH, HEIGHT, &got_x, &got_y);
            if (abs(got_x - x) > 1 || abs(got_y - y) > 1) return 0;
        }
    }
    return 1;
}

int main(void)
{
    int all = 1, noisy = 1;
    for (int way = 0; way < 8; way++) {
        all &= follows(way, 0);
        noisy &= follows(way, 40);
    }
    check("every pixel, whatever way the panel is mounted", all);
    check("noise that evens out", noisy);

    eos_touch_calibration_t c;
    const int same[4][2] = { { 900, 900 }, { 905, 910 }, { 890, 900 }, { 900, 905 } };
    check("four touches at the same place are refused", !eos_touch_solve(same, MARGIN, WIDTH, HEIGHT, &c));
    const int skewed[4][2] = { { 500, 500 }, { 3500, 500 }, { 2000, 3500 }, { 3500, 3500 } };
    check("a cross missed by far is refused", !eos_touch_solve(skewed, MARGIN, WIDTH, HEIGHT, &c));

    int x, y;
    c = (eos_touch_calibration_t){ false, 300, 3800, 3700, 400 };
    eos_touch_convert(&c, 0, 4095, WIDTH, HEIGHT, &x, &y);
    check("beyond the edges: the closest pixel", x == 0 && y == 0);
    eos_touch_convert(&c, 4095, 0, WIDTH, HEIGHT, &x, &y);
    check("and on the other side", x == WIDTH - 1 && y == HEIGHT - 1);
    return s_failed != 0;
}
