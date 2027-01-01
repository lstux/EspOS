/*
 * Orol ("eagle"): flying over mountains. For now the landscape alone, to see how fast it can be: a height map drawn
 * column by column from near to far, as in the old "voxel" simulators, and enlarged to the display by the pixel
 * accelerator of the ESP32-P4 (eos_gfx_frame()). Against jagged and flickering pictures: the heights and the light are
 * blended between the cells, the far ground is read in a smaller map, and the top edge of each slope is softened.
 * Both cores of the chip draw, taking columns in turns. A slope is shaded from one sample to the next, and where
 * two kinds of ground meet their colours are mixed.
 *
 * Touch: left or right of the middle to turn, above or below to dive or climb. The top left corner: 512 or 1024
 * columns, to compare. The top right corner, Esc or B: quit.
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
#define WIDTH 1024              /* of the buffer; s_width of it are drawn */
#define STEPS 320               /* samples along a column, at most */
#define HEIGHT 300
#define FAR 420.0f              /* cells seen */
#define SHADES 32               /* of fog */
#define COLOURS 256
#define LAKE 58                 /* height of the water */
#define LEVELS 3                /* of the map: whole, half, quarter */
#define CHUNK 16                /* columns that a core takes at a time */

/* A cell: the height above, the colour below */
static uint16_t *s_map[LEVELS];
static uint16_t s_palette[SHADES][COLOURS];
static uint16_t s_sky[HEIGHT * 2];      /* from far below the horizon to far above */
static uint16_t *s_frame;
static int s_width = 512;
/* The samples along a column are at the same distances for all: worked out once */
static struct { float z, scale; uint8_t level, shade; } s_steps[STEPS];
static int s_step_count;
static uint8_t s_round[256];            /* smoothstep of a fraction: rounder mountains than straight blending */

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

static void make_steps(void)
{
    float step = 0.8f;
    s_step_count = 0;
    for (float z = 3; z < FAR && s_step_count < STEPS; z += step, step += 0.011f) {
        const float far = z / FAR;
        s_steps[s_step_count].z = z;
        s_steps[s_step_count].scale = WIDTH / 2 * 0.62f * 0.55f * 256 / z;      /* of a view 512 wide */
        s_steps[s_step_count].level = z < 130 ? 0 : z < 260 ? 1 : 2;
        s_steps[s_step_count].shade = (uint8_t)(far * far * (SHADES - 1));
        s_step_count++;
    }
    for (int i = 0; i < 256; i++) s_round[i] = (uint8_t)(smooth(i / 256.0f) * 256);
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
            s_map[0][y * MAP + x] = (uint16_t)(h << 8 | kind << 5 | light);
        }
    }
    free(heights);
    /* Each smaller map: the heights and the light of four cells averaged, the ground of one of them */
    for (int level = 1; level < LEVELS; level++) {
        const int side = MAP >> level;
        const uint16_t *fine = s_map[level - 1];
        for (int y = 0; y < side; y++) {
            for (int x = 0; x < side; x++) {
                const uint16_t *from = fine + 2 * y * 2 * side + 2 * x;
                const unsigned a = from[0], b = from[1], c = from[2 * side], d = from[2 * side + 1];
                const unsigned h = ((a >> 8) + (b >> 8) + (c >> 8) + (d >> 8)) / 4;
                const unsigned light = ((a & 31) + (b & 31) + (c & 31) + (d & 31)) / 4;
                s_map[level][y * side + x] = (uint16_t)(h << 8 | (a & 0xE0) | light);
            }
        }
    }
    return true;
}

/* ---- The view ---- */

typedef struct { float x, y, height, heading, pitch, roll; } eagle_t;

/* @a alpha of 32 parts of @a over on @a under, the three colours of a pixel at once */
static inline uint16_t mix(uint16_t under, uint16_t over, unsigned alpha)
{
    const uint32_t a = (under | (uint32_t)under << 16) & 0x07E0F81F, b = (over | (uint32_t)over << 16) & 0x07E0F81F;
    const uint32_t m = ((a * (32 - alpha) + b * alpha) >> 5) & 0x07E0F81F;
    return (uint16_t)(m | m >> 16);
}

/* Column by column, from near to far: each only adds what rises above what is already there */
static void render_column(const eagle_t *eagle, int x, float sine, float cosine)
{
    uint16_t *column = s_frame + x * HEIGHT;        /* from the bottom up */
    const float centred = x - s_width / 2, side = centred / (s_width * 0.62f);
    const float dx = cosine - sine * side, dy = sine + cosine * side;
    /* The horizon from the bottom: it leans when the eagle turns. Heights in 256ths of a pixel */
    const int horizon = (int)((HEIGHT / 2 + eagle->pitch + eagle->roll * centred * (512.0f / s_width)) * 256);
    const int height_of_eye = (int)(eagle->height * 256);
    int drawn = 0;
    unsigned edge = 0;              /* how much of the pixel at drawn the slope below covers, of 32 */
    uint16_t edge_colour = 0;
    int joined = -2;                /* the last sample that added something */
    for (int i = 0; i < s_step_count && drawn < HEIGHT; i++) {
        const float z = s_steps[i].z;
        const int level = s_steps[i].level, cells = MAP >> level, mask = cells - 1;
        /* The place in the map of this level, with 8 bits of fraction */
        const int px = (int)((eagle->x + dx * z) * (256 >> level)), py = (int)((eagle->y + dy * z) * (256 >> level));
        const int mx = (px >> 8) & mask, my = (py >> 8) & mask, fx = s_round[px & 255], fy = s_round[py & 255];
        const uint16_t *map = s_map[level];
        const uint16_t *row = map + my * cells, *next = map + ((my + 1) & mask) * cells;
        const unsigned a = row[mx], b = row[(mx + 1) & mask], c = next[mx], d = next[(mx + 1) & mask];
        const int top_h = (int)(a >> 8) * (256 - fx) + (int)(b >> 8) * fx, low_h = (int)(c >> 8) * (256 - fx) + (int)(d >> 8) * fx;
        const int height = (top_h * (256 - fy) + low_h * fy) >> 8;        /* in 256ths */
        const int top = horizon + (int)((height - height_of_eye) * s_steps[i].scale) / 256;
        if ((top >> 8) <= drawn) continue;
        const int top_light = (int)(a & 31) * (256 - fx) + (int)(b & 31) * fx, low_light = (int)(c & 31) * (256 - fx) + (int)(d & 31) * fx;
        const unsigned light = (unsigned)(top_light * (256 - fy) + low_light * fy) >> 16;
        const uint16_t *shades = s_palette[s_steps[i].shade];
        uint16_t colour;
        if (level < 2 && (((a ^ b) | (a ^ c) | (a ^ d)) & 0xE0)) {      /* a border between two grounds */
            colour = mix(mix(shades[(a & 0xE0) | light], shades[(b & 0xE0) | light], fx >> 3),
                         mix(shades[(c & 0xE0) | light], shades[(d & 0xE0) | light], fx >> 3), fy >> 3);
        } else {
            colour = shades[(a & 0xE0) | light];
        }
        int last = top >> 8;
        if (last > HEIGHT) last = HEIGHT;
        int k = drawn;
        const int span = last - k;
        if (joined == i - 1 && span > 1) {
            /* The same slope as the sample before: from its colour to this one */
            unsigned part = 0;
            const unsigned more = (32u << 8) / span;
            for (; k < last; k++, part += more) column[k] = mix(edge_colour, colour, part >> 8);
        } else {
            if (edge) column[k] = mix(colour, edge_colour, edge), k++;
            while (k < last) column[k++] = colour;
        }
        drawn = last;
        joined = i;
        edge = (top >> 3) & 31;
        edge_colour = colour;
    }
    if (drawn < HEIGHT) {
        int from = drawn - (horizon >> 8) + HEIGHT;        /* into the sky's colours */
        from = from < 0 ? 0 : from > HEIGHT ? HEIGHT : from;
        memcpy(column + drawn, s_sky + from, (HEIGHT - drawn) * sizeof(*column));
        if (edge) column[drawn] = mix(column[drawn], edge_colour, edge);
    }
}

/* ---- Figures on the picture ---- */

/* 3 x 5 dots of each figure, line by line from the top, the left dot in the higher bit */
static const uint16_t s_figures[10] = { 0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF };

/* A dot is a square on the display, whatever the number of columns. @param x, y dots from the top left, of 512 x 300 */
static void dot(int x, int y, uint16_t colour)
{
    const int wide = s_width / 512;
    for (int i = 0; i < 2 * wide; i++) {
        for (int j = 0; j < 2; j++) s_frame[(x * wide + i) * HEIGHT + HEIGHT - 1 - y - j] = colour;
    }
}

/* @return where the next one goes */
static int number(int x, int y, int value)
{
    int digits = 1;
    for (int rest = value; rest >= 10; rest /= 10) digits++;
    for (int d = digits - 1, rest = value; d >= 0; d--, rest /= 10) {
        for (int bit = 0; bit < 15; bit++) {
            if (!(s_figures[rest % 10] & 1 << (14 - bit))) continue;
            const int px = x + d * 8 + bit % 3 * 2, py = y + bit / 3 * 2;
            dot(px + 1, py + 1, EOS_BLACK);         /* its shadow, to be read on the sky and on snow */
            dot(px, py, EOS_WHITE);
        }
    }
    return x + digits * 8;
}

/* ---- Both cores ---- */

static const eagle_t *s_view;
static float s_sine, s_cosine;
static int s_column;                /* the next to be taken */
static TaskHandle_t s_helper, s_main;
static volatile bool s_stop;

static void draw_columns(void)
{
    int from;
    while ((from = __atomic_fetch_add(&s_column, CHUNK, __ATOMIC_RELAXED)) < s_width) {
        for (int x = from; x < from + CHUNK && x < s_width; x++) render_column(s_view, x, s_sine, s_cosine);
    }
}

static void helper(void *arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s_stop) break;
        draw_columns();
        xTaskNotifyGive(s_main);
    }
    xTaskNotifyGive(s_main);        /* the code is about to be unloaded: says that it has left it */
    vTaskDelete(NULL);
}

static void render(const eagle_t *eagle)
{
    s_view = eagle;
    s_sine = sinf(eagle->heading);
    s_cosine = cosf(eagle->heading);
    s_column = 0;
    if (s_helper) xTaskNotifyGive(s_helper);
    draw_columns();
    if (s_helper) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}

static void free_all(void)
{
    for (int level = 0; level < LEVELS; level++) {
        free(s_map[level]);
        s_map[level] = NULL;
    }
    free(s_frame);
}

static int orol_main(int argc, char **argv)
{
    bool memory = (s_frame = malloc(WIDTH * HEIGHT * sizeof(*s_frame))) != NULL;
    for (int level = 0; level < LEVELS; level++) {
        s_map[level] = malloc((MAP >> level) * (MAP >> level) * sizeof(uint16_t));
        memory &= s_map[level] != NULL;
    }
    if (!memory) {
        printf("orol: not enough memory\n");
        free_all();
        return 1;
    }
    make_colours();
    make_steps();
    printf("orol: making the mountains...\n");
    if (!make_map() || eos_gfx_begin() != ESP_OK) {
        printf("orol: no memory, or no display\n");
        free_all();
        return 1;
    }
    eagle_t eagle = { .x = 100, .y = 100, .height = 150 };
    s_main = xTaskGetCurrentTaskHandle();
    s_stop = false;
    s_helper = NULL;
    xTaskCreatePinnedToCore(helper, "orol", 4096, NULL, uxTaskPriorityGet(NULL), &s_helper, 1 - xPortGetCoreID());
    float turn = 0, climb = 0;
    int64_t last = esp_timer_get_time(), since = last, touched = 0;
    int frames = 0, rate = 0;
    bool corner = false;        /* the finger is still in the top left corner */
    int64_t drawing = 0, showing = 0;
    for (;;) {
        const int64_t now = esp_timer_get_time();
        float elapsed = (now - last) / 1e6f;
        if (elapsed > 0.1f) elapsed = 0.1f;
        last = now;

        int tx, ty;
        float want_turn = 0, want_climb = 0;
        if (eos_touch_read(&tx, &ty)) {
            if (tx < 100 && ty < 100) {
                if (!corner) {
                    s_width = s_width == 1024 ? 512 : 1024;
                    printf("orol: %d columns\n", s_width);
                }
                corner = true;
                touched = now;
                tx = eos_gfx_width() / 2;       /* not a steering touch */
                ty = eos_gfx_height() / 2;
            }
            touched = now;
            if (tx > eos_gfx_width() - 100 && ty < 100) break;
            want_turn = (tx - eos_gfx_width() / 2) / (eos_gfx_width() / 2.0f);
            want_climb = (ty - eos_gfx_height() / 2) / (eos_gfx_height() / 2.0f);     /* pull down to climb */
        } else {
            corner = false;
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
        const float ground = s_map[0][((int)eagle.y & MASK) * MAP + ((int)eagle.x & MASK)] >> 8;
        if (eagle.height < ground + 14) eagle.height += (ground + 14 - eagle.height) * ease * 3;
        if (eagle.height > 320) eagle.height = 320;

        const int64_t start = esp_timer_get_time();
        render(&eagle);
        const int64_t drawn = esp_timer_get_time();
        const int after = number(8, 8, s_width);            /* columns, then images a second */
        if (rate) number(after + 10, 8, rate);
        if (eos_gfx_frame(s_frame, s_width, HEIGHT) != ESP_OK) {
            printf("orol: this display cannot be filled this way\n");
            break;
        }
        drawing += drawn - start;
        showing += esp_timer_get_time() - drawn;
        frames++;
        if (now - since >= 1000000) {
            rate = (int)(frames * 1000000LL / (now - since));
            printf("orol: %d columns, %d images/s, drawing %d ms, enlarging %d ms\n", s_width, rate,
                   (int)(drawing / frames / 1000), (int)(showing / frames / 1000));
            since = now;
            frames = 0;
            drawing = showing = 0;
        }
        vTaskDelay(1);
    }
    if (s_helper) {
        s_stop = true;
        xTaskNotifyGive(s_helper);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    eos_gfx_end();
    free_all();
    return 0;
}

EOS_APP(orol_main)
