/* The mountains of Orol: a height map made at the start, drawn column by column by both cores. */
#pragma GCC optimize("O3", "fast-math")

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "orol.h"
#include "eos_gfx.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define STEPS 320               /* samples along a column, at most */
#define FAR 420.0f              /* cells seen */
#define SHADES 32               /* of fog */
#define COLOURS 256
#define LAKE 58                 /* height of the water */
#define LEVELS 3                /* of the map: whole, half, quarter */
#define CHUNK 16                /* columns that a core takes at a time */

/* A cell: the height above, the colour below */
static uint16_t *s_map[LEVELS];
static uint16_t s_palette[SHADES][COLOURS];
/* All round the eagle, column by column from far below the horizon to far above */
#define AZIMUTHS 1024
#define SKY_ROWS (HEIGHT * 2)
static uint16_t *s_sky;
static struct { float z, scale; uint8_t level, shade; } s_steps[STEPS];
static int s_step_count;
static uint8_t s_round[256];

int16_t g_hidden[SLICES][WIDTH];
static float s_slices[SLICES];
static uint8_t *s_clouds;               /* how thick, for each point of the sky: the same in all moments */
static uint8_t s_wave[256];
static int s_ripple;                    /* the time, for the water */

typedef struct {
    float haze[3], top[3], sun[3], sun_up, cloud[3];
    float light[3];                     /* what the light of the moment does to the colours */
    uint8_t ground[8][3];
} mood_t;

#define SUMMER { { 46, 112, 168 }, { 112, 158, 62 }, { 48, 108, 56 }, { 32, 82, 48 }, { 138, 128, 118 }, { 104, 96, 94 }, { 238, 242, 250 }, { 168, 140, 100 } }

static const mood_t s_moods[4] = {
    /* dawn */    { { 244, 188, 170 }, { 72, 92, 168 }, { 255, 226, 180 }, 52, { 255, 196, 180 }, { 1.06f, 0.9f, 0.88f }, SUMMER },
    /* day */     { { 178, 204, 232 }, { 46, 100, 196 }, { 255, 244, 206 }, 118, { 252, 250, 246 }, { 1, 1, 1 }, SUMMER },
    /* evening */ { { 250, 152, 92 }, { 62, 52, 128 }, { 255, 190, 90 }, 44, { 255, 140, 110 }, { 1.12f, 0.8f, 0.64f }, SUMMER },
    /* winter */  { { 206, 218, 232 }, { 96, 128, 180 }, { 255, 250, 232 }, 80, { 246, 248, 252 }, { 0.96f, 0.99f, 1.06f },
                    { { 150, 188, 214 }, { 222, 230, 240 }, { 96, 124, 120 }, { 62, 92, 96 }, { 150, 150, 158 }, { 112, 112, 124 }, { 246, 249, 255 }, { 196, 204, 218 } } },
};
static const mood_t *s_mood = &s_moods[1];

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


static void make_colours(void)
{
    for (int shade = 0; shade < SHADES; shade++) {
        const float mist = (float)shade / (SHADES - 1);
        for (int i = 0; i < COLOURS; i++) {
            const int kind = i >> 5;
            const float light = 0.45f + (i & 31) / 31.0f * 0.85f;
            float c[3];
            for (int k = 0; k < 3; k++) c[k] = s_mood->ground[kind][k] * light * s_mood->light[k] * (1 - mist) + s_mood->haze[k] * mist;
            s_palette[shade][i] = (uint16_t)rgb(c[0], c[1], c[2]);
        }
    }
}

static void make_steps(void)
{
    float step = 0.8f;
    s_step_count = 0;
    for (float z = 3; z < FAR && s_step_count < STEPS; z += step, step += 0.011f) {
        const float far = z / FAR;
        s_steps[s_step_count].z = z;
        s_steps[s_step_count].scale = FOCAL_UP * 256 / z;      /* of a view 512 wide */
        s_steps[s_step_count].level = z < 130 ? 0 : z < 260 ? 1 : 2;
        s_steps[s_step_count].shade = (uint8_t)(far * far * (SHADES - 1));
        s_step_count++;
    }
    for (int i = 0; i < SLICES; i++) s_slices[i] = 6 * powf(FAR / 6, (float)i / (SLICES - 1));
    for (int i = 0; i < 256; i++) s_wave[i] = (uint8_t)(16 + 7 * sinf(i * 6.2831853f / 256));
    for (int i = 0; i < 256; i++) s_round[i] = (uint8_t)(smooth(i / 256.0f) * 256);
}

/* Flat, long clouds, thinner near the horizon; the same in every moment */
static void make_clouds(void)
{
    for (int az = 0; az < AZIMUTHS; az++) {
        for (int row = 0; row < SKY_ROWS; row++) {
            const float above = row - HEIGHT;
            float cloud = 0;
            if (above > 8) {
                const int y = (int)above * 2 & MASK, x = az & MASK;
                cloud = 0.64f * noise(x, y, 64, 301) + 0.31f * noise(x, y, 32, 302) + 0.05f * noise(x, y, 8, 303);
                cloud = (cloud - 0.52f) * 3.2f;
                cloud = cloud < 0 ? 0 : cloud > 1 ? 1 : cloud;
                if (above < 60) cloud *= (above - 8) / 52;
            }
            s_clouds[az * SKY_ROWS + row] = (uint8_t)(cloud * 230);
        }
    }
}

/* The colour getting deeper upwards, the clouds, and the sun where the light of the ground comes from */
static void make_sky(void)
{
    const float sun_az = AZIMUTHS * 0.625f;
    for (int az = 0; az < AZIMUTHS; az++) {
        float to_sun = fabsf(az - sun_az);
        if (to_sun > AZIMUTHS / 2) to_sun = AZIMUTHS - to_sun;
        to_sun *= 2 * 3.14159f / AZIMUTHS * FOCAL;          /* in pixels */
        for (int row = 0; row < SKY_ROWS; row++) {
            const float above = row - HEIGHT;               /* pixels over the horizon */
            float up = above / 210.0f;
            up = up < 0 ? 0 : up > 1 ? 1 : up;
            float c[3];
            const float cloud = s_clouds[az * SKY_ROWS + row] / 255.0f;
            for (int k = 0; k < 3; k++) {
                c[k] = s_mood->haze[k] + (s_mood->top[k] - s_mood->haze[k]) * up;
                c[k] += (s_mood->cloud[k] - c[k]) * cloud;
            }
            if (to_sun < 130 && fabsf(above - s_mood->sun_up) < 130) {
                const float away = sqrtf(to_sun * to_sun + (above - s_mood->sun_up) * (above - s_mood->sun_up));
                if (away < 130) {
                    const float glow = away < 15 ? 1 : (1 - (away - 15) / 115) * (1 - (away - 15) / 115) * 0.65f;
                    for (int k = 0; k < 3; k++) c[k] += (s_mood->sun[k] - c[k]) * glow;
                }
            }
            s_sky[az * SKY_ROWS + row] = (uint16_t)rgb(c[0], c[1], c[2]);
        }
    }
}

void land_mood(int mood)
{
    s_mood = &s_moods[mood & 3];
    make_colours();
    make_sky();
}

uint16_t land_tint(int r, int g, int b, float depth)
{
    float mist = depth / FAR;
    mist = mist * mist;
    mist = mist > 1 ? 1 : mist;
    const int c[3] = { r, g, b };
    float out[3];
    for (int k = 0; k < 3; k++) out[k] = c[k] * s_mood->light[k] * (1 - mist) + s_mood->haze[k] * mist;
    return (uint16_t)rgb(out[0], out[1], out[2]);
}

const int16_t *land_hidden(float depth)
{
    int slice = 0;
    while (slice + 1 < SLICES && s_slices[slice + 1] <= depth) slice++;
    return g_hidden[slice];
}

bool land_project(const view_t *view, float x, float y, float height, float *sx, float *sy, float *depth)
{
    const float dx = x - view->x, dy = y - view->y;
    const float sine = sinf(view->heading), cosine = cosf(view->heading);
    const float forward = dx * cosine + dy * sine, side = -dx * sine + dy * cosine;
    if (forward < 4 || forward > FAR) return false;
    *sx = WIDTH / 2 + side / forward * FOCAL;
    *sy = HEIGHT / 2 + view->pitch + view->roll * (*sx - WIDTH / 2) + (height - view->height) * FOCAL_UP / forward;
    *depth = forward;
    return true;
}

int land_kind(float x, float y) { return (s_map[0][((int)y & MASK) * MAP + ((int)x & MASK)] >> 5) & 7; }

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

/* @a alpha of 32 parts of @a over on @a under, the three colours of a pixel at once */
static inline uint16_t mix(uint16_t under, uint16_t over, unsigned alpha)
{
    const uint32_t a = (under | (uint32_t)under << 16) & 0x07E0F81F, b = (over | (uint32_t)over << 16) & 0x07E0F81F;
    const uint32_t m = ((a * (32 - alpha) + b * alpha) >> 5) & 0x07E0F81F;
    return (uint16_t)(m | m >> 16);
}

/* Column by column, from near to far: each only adds what rises above what is already there */
static void render_column(const view_t *eagle, int x, float sine, float cosine)
{
    uint16_t *column = s_frame + x * HEIGHT;        /* from the bottom up */
    const float centred = x - WIDTH / 2, side = centred / (WIDTH * 0.62f);
    int mark = 0;
    const float dx = cosine - sine * side, dy = sine + cosine * side;
    /* The horizon from the bottom: it leans when the eagle turns. Heights in 256ths of a pixel */
    const int horizon = (int)((HEIGHT / 2 + eagle->pitch + eagle->roll * centred * 1) * 256);
    const int height_of_eye = (int)(eagle->height * 256);
    const int az = (int)((eagle->heading + atan2f(side, 1)) * (AZIMUTHS / (2 * 3.14159265f))) & (AZIMUTHS - 1);
    int drawn = 0;
    unsigned edge = 0;              /* how much of the pixel at drawn the slope below covers, of 32 */
    uint16_t edge_colour = 0;
    int joined = -2;                /* the last sample that added something */
    for (int i = 0; i < s_step_count && drawn < HEIGHT; i++) {
        const float z = s_steps[i].z;
        while (mark < SLICES && z >= s_slices[mark]) g_hidden[mark++][x] = (int16_t)drawn;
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
        if (!(a & 0xE0) && level < 2) {             /* water */
            const unsigned ripple = s_wave[(mx * 23 + my * 11 + s_ripple) & 255] + s_wave[(my * 31 - mx * 7 + s_ripple * 2) & 255];
            colour = shades[ripple >> 2];
            const unsigned far_part = i >> 4;
            colour = mix(colour, s_sky[az * SKY_ROWS + HEIGHT + 30], far_part < 20 ? 6 + far_part : 26);
            if ((((unsigned)(mx * 73856093) ^ (unsigned)(my * 19349663)) + (s_ripple >> 2) * 977u) % 97 == 0) colour = mix(colour, 0xFFFF, 24);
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
    while (mark < SLICES) g_hidden[mark++][x] = (int16_t)drawn;
    if (drawn < HEIGHT) {
        int from = drawn - (horizon >> 8) + HEIGHT;        /* into the sky's colours */
        from = from < 0 ? 0 : from > HEIGHT ? HEIGHT : from;
        memcpy(column + drawn, s_sky + az * SKY_ROWS + from, (HEIGHT - drawn) * sizeof(*column));
        if (edge) column[drawn] = mix(column[drawn], edge_colour, edge);
    }
}

/* ---- Both cores ---- */

static const view_t *s_view;
static float s_sine, s_cosine;
static int s_column;                /* the next to be taken */
static TaskHandle_t s_helper, s_main;
static volatile bool s_stop;

static void draw_columns(void)
{
    int from;
    while ((from = __atomic_fetch_add(&s_column, CHUNK, __ATOMIC_RELAXED)) < WIDTH) {
        for (int x = from; x < from + CHUNK && x < WIDTH; x++) render_column(s_view, x, s_sine, s_cosine);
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

void land_render(const view_t *eagle, float time)
{
    s_ripple = (int)(time * 60);
    s_view = eagle;
    s_sine = sinf(eagle->heading);
    s_cosine = cosf(eagle->heading);
    s_column = 0;
    if (s_helper) xTaskNotifyGive(s_helper);
    draw_columns();
    if (s_helper) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}


/* ---- What the game asks ---- */

bool land_start(uint16_t *frame)
{
    s_frame = frame;
    bool memory = true;
    for (int level = 0; level < LEVELS; level++) {
        s_map[level] = malloc((MAP >> level) * (MAP >> level) * sizeof(uint16_t));
        memory &= s_map[level] != NULL;
    }
    s_sky = malloc(AZIMUTHS * SKY_ROWS * sizeof(*s_sky));
    s_clouds = malloc(AZIMUTHS * SKY_ROWS);
    if (!memory || !s_sky || !s_clouds) return false;
    make_clouds();
    land_mood(1);
    make_steps();
    if (!make_map()) return false;
    s_main = xTaskGetCurrentTaskHandle();
    s_stop = false;
    s_helper = NULL;
    xTaskCreatePinnedToCore(helper, "orol", 4096, NULL, uxTaskPriorityGet(NULL), &s_helper, 1 - xPortGetCoreID());
    return true;
}

void land_end(void)
{
    if (s_helper) {
        s_stop = true;
        xTaskNotifyGive(s_helper);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(20));
        s_helper = NULL;
    }
    for (int level = 0; level < LEVELS; level++) {
        free(s_map[level]);
        s_map[level] = NULL;
    }
    free(s_sky);
    free(s_clouds);
    s_sky = NULL;
    s_clouds = NULL;
}

void land_target(uint16_t *frame) { s_frame = frame; }

float land_height(float x, float y) { return s_map[0][((int)y & MASK) * MAP + ((int)x & MASK)] >> 8; }
