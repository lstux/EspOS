/*
 * What stands on the ground: pines in the forests, chalets and sheep in the meadows, and a castle on a hill. Flat
 * pictures that face the eye, sized by the distance, hidden by the slopes in front of them (land_hidden()).
 */
#pragma GCC optimize("O3", "fast-math")

#include <math.h>
#include <stdlib.h>
#include "orol.h"
#include "eos_gfx.h"
#include "esp_random.h"

#define TREES 2600
#define CHALETS 40
#define SHEEP 120
#define MOST_SEEN 180
#define TREE_FAR 150.0f
#define HOUSE_FAR 300.0f

typedef enum { TREE, CHALET, A_SHEEP, CASTLE } kind_t;
typedef struct { float x, y, height; uint8_t kind, size; } thing_t;

static thing_t s_things[TREES + CHALETS + SHEEP + 1];
static int s_count;

static void put(float x, float y, kind_t kind, int size) { s_things[s_count++] = (thing_t){ x, y, land_height(x, y), (uint8_t)kind, (uint8_t)size }; }

/* On ground of one of two kinds, and nearly flat when @a flat */
static bool find(float *x, float *y, int one, int other, bool flat)
{
    for (int tries = 0; tries < 60; tries++) {
        *x = esp_random() % MAP;
        *y = esp_random() % MAP;
        const int kind = land_kind(*x, *y);
        if (kind != one && kind != other) continue;
        if (flat && (fabsf(land_height(*x + 3, *y) - land_height(*x, *y)) > 2 || fabsf(land_height(*x, *y + 3) - land_height(*x, *y)) > 2)) continue;
        return true;
    }
    return false;
}

void scenery_start(void)
{
    float x, y;
    s_count = 0;
    for (int i = 0; i < TREES; i++) {
        if (find(&x, &y, LAND_FOREST, LAND_DARK_FOREST, false)) put(x, y, TREE, 5 + esp_random() % 4);
    }
    /* Hamlets of a few chalets, and flocks */
    for (int village = 0; village < CHALETS / 5; village++) {
        if (!find(&x, &y, LAND_MEADOW, LAND_PATH, true)) continue;
        for (int i = 0; i < 5; i++) put(x + (int)(esp_random() % 22) - 11, y + (int)(esp_random() % 22) - 11, CHALET, 4 + esp_random() % 2);
    }
    for (int flock = 0; flock < SHEEP / 12; flock++) {
        if (!find(&x, &y, LAND_MEADOW, LAND_MEADOW, true)) continue;
        for (int i = 0; i < 12; i++) put(x + (int)(esp_random() % 14) - 7, y + (int)(esp_random() % 14) - 7, A_SHEEP, 2);
    }
    /* The castle stands high above the start */
    float best_x = 180, best_y = 150, best = 0;
    for (int i = 0; i < 400; i++) {
        x = 120 + esp_random() % 160;
        y = 110 + esp_random() % 160;
        const float h = land_height(x, y);
        if (h > best && h < 165) {
            best = h;
            best_x = x;
            best_y = y;
        }
    }
    put(best_x, best_y, CASTLE, 14);
}

/* A rectangle or a triangle standing on (x, y), in units of @a u pixels */
static void box(float x, float y, float u, float left, float bottom, float width, float height, uint16_t colour, const int16_t *hidden)
{
    draw_rect(x + left * u, y + bottom * u, width * u, height * u, colour, hidden);
}

static void roof(float x, float y, float u, float left, float bottom, float width, float height, uint16_t colour, const int16_t *hidden)
{
    draw_peak(x + (left + width / 2) * u, y + bottom * u, width / 2 * u, height * u, colour, hidden);
}

static void draw(const thing_t *t, float x, float y, float depth, int mood)
{
    const float u = t->size * FOCAL_UP / depth / 5;        /* a fifth of its height */
    if (u < 0.25f) return;
    const int16_t *hidden = land_hidden(depth);
    const bool snow = mood == 3;
    if (t->kind == TREE) {
        const uint16_t dark = land_tint(14, 46, 34, depth), light = land_tint(30, 70, 44, depth);
        if (u > 1.5f) box(x, y, u, -0.3f, 0, 0.6f, 1.2f, land_tint(86, 58, 40, depth), hidden);
        roof(x, y, u, -1.7f, 0.8f, 3.4f, 2.6f, dark, hidden);
        roof(x, y, u, -1.35f, 2.2f, 2.7f, 2.4f, light, hidden);
        if (u > 0.8f) roof(x, y, u, -0.95f, 3.5f, 1.9f, 2.0f, snow ? land_tint(240, 246, 255, depth) : dark, hidden);
    } else if (t->kind == CHALET) {
        box(x, y, u, -2.6f, 0, 5.2f, 2.6f, land_tint(150, 98, 58, depth), hidden);
        box(x, y, u, -2.6f, 0, 5.2f, 0.7f, land_tint(226, 220, 206, depth), hidden);
        if (u > 1.2f) {
            box(x, y, u, -1.7f, 1.1f, 0.9f, 0.9f, land_tint(255, 220, 120, depth), hidden);
            box(x, y, u, 0.8f, 1.1f, 0.9f, 0.9f, land_tint(255, 220, 120, depth), hidden);
            box(x, y, u, 1.2f, 3.2f, 0.7f, 1.6f, land_tint(110, 100, 96, depth), hidden);
        }
        roof(x, y, u, -3.4f, 2.5f, 6.8f, 2.6f, snow ? land_tint(238, 244, 255, depth) : land_tint(170, 62, 46, depth), hidden);
    } else if (t->kind == A_SHEEP) {
        const float s = u * 1.6f;
        box(x, y, s, -0.9f, 0, 0.35f, 0.8f, land_tint(50, 40, 36, depth), hidden);
        box(x, y, s, 0.5f, 0, 0.35f, 0.8f, land_tint(50, 40, 36, depth), hidden);
        draw_glow(x, y + 1.4f * s, 1.5f * s, 1.0f * s, land_tint(244, 240, 230, depth), 32, hidden);
        draw_glow(x + 1.4f * s, y + 1.9f * s, 0.6f * s, 0.55f * s, land_tint(62, 50, 44, depth), 32, hidden);
    } else {
        /* Walls, two round towers and a keep, with red roofs and a flag */
        const float s = u * 0.5f;
        const uint16_t stone = land_tint(206, 196, 178, depth), shade = land_tint(164, 154, 140, depth), tile = land_tint(168, 58, 44, depth), hole = land_tint(52, 44, 44, depth);
        box(x, y, s, -8, 0, 16, 5, shade, hidden);
        for (int i = -4; i < 4; i++) box(x, y, s, i * 2 + 0.3f, 5, 1.1f, 1, shade, hidden);
        box(x, y, s, -10, 0, 4, 9, stone, hidden);
        box(x, y, s, 6, 0, 4, 8, stone, hidden);
        roof(x, y, s, -10.6f, 9, 5.2f, 5, tile, hidden);
        roof(x, y, s, 5.4f, 8, 5.2f, 5, tile, hidden);
        box(x, y, s, -3, 0, 6, 12, stone, hidden);
        roof(x, y, s, -3.8f, 12, 7.6f, 5.5f, tile, hidden);
        box(x, y, s, -0.1f, 17, 0.35f, 3, hole, hidden);
        box(x, y, s, 0.2f, 18.6f, 2.4f, 1.3f, tile, hidden);
        box(x, y, s, -1, 0, 2, 3, hole, hidden);
        for (int i = 0; i < 3; i++) box(x, y, s, -2 + i * 1.6f, 8, 0.7f, 1.4f, hole, hidden);
    }
}

static float nearest(float v) { return (float)(int)(v < 0 ? v - 0.5f : v + 0.5f); }

typedef struct { float x, y, depth; const thing_t *thing; } seen_t;

static int farthest_first(const void *a, const void *b)
{
    const float d = ((const seen_t *)b)->depth - ((const seen_t *)a)->depth;
    return d > 0 ? 1 : d < 0 ? -1 : 0;
}

void scenery_draw(const view_t *view, int mood)
{
    static seen_t seen[MOST_SEEN];
    int count = 0;
    const float sine = sinf(view->heading), cosine = cosf(view->heading);
    /* From the last: the castle, the sheep and the chalets have their place before the many trees */
    for (int i = s_count - 1; i >= 0 && count < MOST_SEEN; i--) {
        const thing_t *t = &s_things[i];
        /* The nearest of its copies: the map goes round */
        float dx = t->x - view->x, dy = t->y - view->y;
        dx -= MAP * nearest(dx / MAP);        /* no floorf() is lent to apps */
        dy -= MAP * nearest(dy / MAP);
        const float forward = dx * cosine + dy * sine;
        if (forward < 5 || forward > (t->kind == TREE ? TREE_FAR : HOUSE_FAR)) continue;
        const float side = -dx * sine + dy * cosine;
        if (fabsf(side) > forward + 10) continue;
        const float x = WIDTH / 2 + side / forward * FOCAL;
        const float y = HEIGHT / 2 + view->pitch + view->roll * (x - WIDTH / 2) + (t->height - view->height) * FOCAL_UP / forward;
        seen[count++] = (seen_t){ x, y, forward, t };
    }
    qsort(seen, count, sizeof(seen[0]), farthest_first);
    for (int i = 0; i < count; i++) draw(seen[i].thing, seen[i].x, seen[i].y, seen[i].depth, mood);
}
