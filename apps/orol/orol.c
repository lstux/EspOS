/*
 * Orol ("eagle"): flying over mountains. For now the landscape alone, to see how fast it can be: a height map drawn
 * column by column from near to far, as in the old "voxel" simulators, and enlarged to the display by the pixel
 * accelerator of the ESP32-P4 (eos_gfx_frame()).
 *
 * Touch: left or right of the middle to turn, above or below to dive or climb. The top right corner, Esc or B: quit.
 */
#pragma GCC optimize("O3", "fast-math")

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "eos_app.h"
#include "eos_gfx.h"
#include "eos_input.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAP 512                 /* cells a side, which wrap round */
#define MASK (MAP - 1)
#define WIDTH 512
#define HEIGHT 300
#define FAR 420.0f              /* cells seen */
#define SHADES 32               /* of fog */
#define COLOURS 256
#define LAKE 58                 /* height of the water */

/* A cell: the height above, the colour below */
static uint16_t *s_map;
static uint16_t s_palette[SHADES][COLOURS];
static uint16_t s_sky[HEIGHT * 2];      /* from far below the horizon to far above */
static uint16_t *s_frame;

/* ---- The landscape ---- */

static float smooth(float t) { return t * t * (3 - 2 * t); }

static float random_at(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (h ^ (h >> 16)) % 10000 / 10000.0f;
}

/* Values at the corners of squares of a side, joined smoothly; wraps with the map */
static float noise(int x, int y, int side, unsigned seed)
{
    const int n = MAP / side, cx = x / side, cy = y / side;
    const float fx = smooth((x % side) / (float)side), fy = smooth((y % side) / (float)side);
    const float a = random_at(cx % n, cy % n, seed), b = random_at((cx + 1) % n, cy % n, seed);
    const float c = random_at(cx % n, (cy + 1) % n, seed), d = random_at((cx + 1) % n, (cy + 1) % n, seed);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}

static int rgb(float r, float g, float b)
{
    const int red = r > 255 ? 255 : r < 0 ? 0 : (int)r, green = g > 255 ? 255 : g < 0 ? 0 : (int)g, blue = b > 255 ? 255 : b < 0 ? 0 : (int)b;
    return EOS_RGB(red, green, blue);
}

/* 8 kinds of ground, each in 32 degrees of light */
enum { WATER, MEADOW, FOREST, DARK_FOREST, ROCK, DARK_ROCK, SNOW, PATH };
static const uint8_t s_ground[8][3] = {
    { 46, 112, 168 }, { 112, 158, 62 }, { 48, 108, 56 }, { 32, 82, 48 }, { 138, 128, 118 }, { 104, 96, 94 }, { 238, 242, 250 }, { 168, 140, 100 },
};

static const float s_haze[3] = { 178, 204, 232 };

static void make_colours(void)
{
    for (int shade = 0; shade < SHADES; shade++) {
        const float mist = (float)shade / (SHADES - 1);
        for (int i = 0; i < COLOURS; i++) {
            const int kind = i >> 5;
            const float light = 0.45f + (i & 31) / 31.0f * 0.85f;
            float c[3];
            for (int k = 0; k < 3; k++) c[k] = s_ground[kind][k] * light * (1 - mist) + s_haze[k] * mist;
            s_palette[shade][i] = (uint16_t)rgb(c[0], c[1], c[2]);
        }
    }
    /* Deeper blue upwards, the haze at the horizon (index HEIGHT) and below */
    for (int i = 0; i < HEIGHT * 2; i++) {
        float up = (i - HEIGHT) / 220.0f;
        up = up < 0 ? 0 : up > 1 ? 1 : up;
        s_sky[i] = (uint16_t)rgb(s_haze[0] + (52 - s_haze[0]) * up, s_haze[1] + (108 - s_haze[1]) * up, s_haze[2] + (196 - s_haze[2]) * up);
    }
}

static bool make_map(void)
{
    uint8_t *heights = malloc(MAP * MAP);
    if (!heights) return false;
    const unsigned seed = 1947;
    for (int y = 0; y < MAP; y++) {
        for (int x = 0; x < MAP; x++) {
            /* Ridges (a noise folded on its middle) where a wide noise says that the mountains are */
            const float where = noise(x, y, 256, seed);
            const float ridge = 1 - fabsf(2 * noise(x, y, 64, seed + 1) - 1);
            const float detail = 1 - fabsf(2 * noise(x, y, 32, seed + 2) - 1);
            float h = 40 + 30 * noise(x, y, 128, seed + 3) + 190 * smooth(where) * ridge * ridge + 40 * where * detail
                      + 9 * noise(x, y, 8, seed + 4) + 3 * noise(x, y, 4, seed + 5);
            heights[y * MAP + x] = (uint8_t)(h < LAKE ? LAKE : h > 255 ? 255 : h);
        }
    }
    for (int y = 0; y < MAP; y++) {
        for (int x = 0; x < MAP; x++) {
            const int h = heights[y * MAP + x];
            const int west = heights[y * MAP + ((x - 1) & MASK)], north = heights[((y - 1) & MASK) * MAP + x];
            const int slope = abs(h - west) + abs(h - north);
            const float mix = noise(x, y, 16, 77) + 0.4f * noise(x, y, 4, 78) - 0.2f;
            int kind;
            if (h <= LAKE) kind = WATER;
            else if (h > 168 + mix * 30) kind = slope > 14 ? ROCK : SNOW;
            else if (h > 128 + mix * 20 || slope > 11) kind = mix > 0.55f ? DARK_ROCK : ROCK;
            else if (mix > 0.62f) kind = DARK_FOREST;
            else if (mix > 0.45f) kind = FOREST;
            else kind = h < LAKE + 3 ? PATH : MEADOW;
            /* The sun in the north west; trees are grainy */
            int light = 16 + (h - west) * 2 + (h - north);
            if (kind == FOREST || kind == DARK_FOREST) light += (int)(random_at(x, y, 5) * 10) - 5;
            if (kind == WATER) light = 15 + (int)(noise(x, y, 8, 9) * 6);
            light = light < 0 ? 0 : light > 31 ? 31 : light;
            s_map[y * MAP + x] = (uint16_t)(h << 8 | kind << 5 | light);
        }
    }
    free(heights);
    return true;
}

/* ---- The view ---- */

typedef struct { float x, y, height, heading, pitch, roll; } eagle_t;

/* Column by column, from near to far: each only adds what rises above what is already there */
static void render(const eagle_t *eagle)
{
    const float sine = sinf(eagle->heading), cosine = cosf(eagle->heading);
    const float focal = WIDTH * 0.62f;
    for (int x = 0; x < WIDTH; x++) {
        uint16_t *column = s_frame + x * HEIGHT;        /* from the bottom up */
        const float side = (x - WIDTH / 2) / focal;
        const float dx = cosine - sine * side, dy = sine + cosine * side;
        /* The horizon from the bottom: it leans when the eagle turns */
        const int horizon = HEIGHT / 2 + (int)(eagle->pitch + eagle->roll * (x - WIDTH / 2));
        int drawn = 0;
        float step = 1.0f;
        for (float z = 4; z < FAR && drawn < HEIGHT; z += step, step += 0.012f) {
            const int mx = (int)(eagle->x + dx * z) & MASK, my = (int)(eagle->y + dy * z) & MASK;
            const unsigned cell = s_map[my * MAP + mx];
            int top = horizon + (int)(((int)(cell >> 8) - eagle->height) * focal * 0.55f / z);
            if (top <= drawn) continue;
            if (top > HEIGHT) top = HEIGHT;
            const float far = z / FAR;
            const uint16_t colour = s_palette[(int)(far * far * (SHADES - 1))][cell & 255];
            for (int k = drawn; k < top; k++) column[k] = colour;
            drawn = top;
        }
        if (drawn < HEIGHT) {
            int from = drawn - horizon + HEIGHT;        /* into the sky's colours */
            from = from < 0 ? 0 : from > HEIGHT ? HEIGHT : from;
            memcpy(column + drawn, s_sky + from, (HEIGHT - drawn) * sizeof(*column));
        }
    }
}

static int orol_main(int argc, char **argv)
{
    s_map = malloc(MAP * MAP * sizeof(*s_map));
    s_frame = malloc(WIDTH * HEIGHT * sizeof(*s_frame));
    if (!s_map || !s_frame) {
        printf("orol: not enough memory\n");
        free(s_map);
        free(s_frame);
        return 1;
    }
    make_colours();
    printf("orol: making the mountains...\n");
    if (!make_map() || eos_gfx_begin() != ESP_OK) {
        printf("orol: no memory, or no display\n");
        free(s_map);
        free(s_frame);
        return 1;
    }
    eagle_t eagle = { .x = 100, .y = 100, .height = 150 };
    float turn = 0, climb = 0;
    int64_t last = esp_timer_get_time(), since = last, touched = 0;
    int frames = 0;
    int64_t drawing = 0, showing = 0;
    for (;;) {
        const int64_t now = esp_timer_get_time();
        float elapsed = (now - last) / 1e6f;
        if (elapsed > 0.1f) elapsed = 0.1f;
        last = now;

        int tx, ty;
        float want_turn = 0, want_climb = 0;
        if (eos_touch_read(&tx, &ty)) {
            touched = now;
            if (tx > eos_gfx_width() - 100 && ty < 100) break;
            want_turn = (tx - eos_gfx_width() / 2) / (eos_gfx_width() / 2.0f);
            want_climb = (ty - eos_gfx_height() / 2) / (eos_gfx_height() / 2.0f);     /* pull down to climb */
        }
        eos_key_t key;
        /* A finger held down also sends this key: only a real button or key counts */
        if (eos_key_read(&key, 0) && key == EOS_KEY_BACK && now - touched > 500000) break;
        const float ease = 1 - powf(0.02f, elapsed);
        turn += (want_turn - turn) * ease;
        climb += (want_climb - climb) * ease;

        eagle.heading += turn * 1.4f * elapsed;
        eagle.roll = turn * 0.22f;
        eagle.pitch = -climb * 70;
        eagle.x += cosf(eagle.heading) * 42 * elapsed;
        eagle.y += sinf(eagle.heading) * 42 * elapsed;
        eagle.height += climb * 70 * elapsed;
        /* Never into the ground */
        const float ground = s_map[((int)eagle.y & MASK) * MAP + ((int)eagle.x & MASK)] >> 8;
        if (eagle.height < ground + 14) eagle.height += (ground + 14 - eagle.height) * ease * 3;
        if (eagle.height > 320) eagle.height = 320;

        const int64_t start = esp_timer_get_time();
        render(&eagle);
        const int64_t drawn = esp_timer_get_time();
        if (eos_gfx_frame(s_frame, WIDTH, HEIGHT) != ESP_OK) {
            printf("orol: this display cannot be filled this way\n");
            break;
        }
        drawing += drawn - start;
        showing += esp_timer_get_time() - drawn;
        frames++;
        if (now - since >= 2000000) {
            printf("orol: %d images/s, drawing %d ms, enlarging %d ms\n", (int)(frames * 1000000LL / (now - since)),
                   (int)(drawing / frames / 1000), (int)(showing / frames / 1000));
            since = now;
            frames = 0;
            drawing = showing = 0;
        }
        vTaskDelay(1);
    }
    eos_gfx_end();
    free(s_map);
    free(s_frame);
    return 0;
}

EOS_APP(orol_main)
