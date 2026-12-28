/* Runs on the computer: where the pixels and the touches go on the panels that EspOS turns itself. See firmware.yml. */
#include "eos_turn.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define W 8
#define H 5

static uint16_t s_frame[W * H + 2];

/* A pixel of the image must come out where a finger on it is read back at the same place */
static void check(bool quarter, bool flipped)
{
    const eos_turn_t turn = { W, H, quarter, flipped };
    const int stride = quarter ? H : W, lines = quarter ? W : H;
    for (int x = 0; x < W; x++) for (int y = 0; y < H; y++) for (int w = 1; x + w <= W; w++) for (int h = 1; y + h <= H; h++) {
        uint16_t pixels[W * H];
        for (int i = 0; i < w * h; i++) pixels[i] = 1 + (y + i / w) * W + x + i % w;
        memset(s_frame, 0, sizeof(s_frame));
        size_t first, count;
        eos_turn_copy(&turn, s_frame + 1, x, y, w, h, pixels, &first, &count);
        assert(!s_frame[0] && !s_frame[W * H + 1]);
        assert(first + count <= W * H && s_frame[1 + first] && s_frame[first + count]);
        int written = 0;
        for (int i = 0; i < W * H; i++) {
            if (!s_frame[1 + i]) continue;
            written++;
            assert(i >= (int)first && i < (int)(first + count));
            int tx, ty;
            assert(eos_turn_from_panel(&turn, i % stride, i / stride, &tx, &ty));
            assert(s_frame[1 + i] == 1 + ty * W + tx);
        }
        assert(written == w * h);
    }
    int x, y;
    assert(!eos_turn_from_panel(&turn, stride, 0, &x, &y) && !eos_turn_from_panel(&turn, 0, lines, &x, &y));
}

int main(void)
{
    for (int i = 0; i < 4; i++) check(i & 1, i & 2);
    /* The direction itself: the left edge of the image is at the top of the portrait panel */
    const eos_turn_t portrait = { W, H, true, false };
    int x, y;
    assert(eos_turn_from_panel(&portrait, H - 1, 0, &x, &y) && x == 0 && y == 0);
    /* A portrait image on a landscape panel, turned the other way: its top is at the left of the panel, its left at the bottom */
    const eos_turn_t landscape = { W, H, true, true };
    assert(eos_turn_from_panel(&landscape, 0, W - 1, &x, &y) && x == 0 && y == 0);
    printf("turn: ok\n");
    return 0;
}
