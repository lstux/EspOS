/*
 * Pictures that move with what eos_player plays: a spectrum, a VU meter, the wave, and a halo of the spectrum. Each
 * is an object that draws itself, 25 times a second while there is something to show.
 */
#include "eos_ui_priv.h"
#include "eos_player.h"
#include "eos_spectrum.h"

#include <math.h>
#include <string.h>

#define BANDS 32
#define POINTS 128
#define PERIOD_MS 40
#define FALL 0.07f          /* a step down, of the whole height */
#define PEAK_FALL 0.015f

typedef enum { SPECTRUM, VU, WAVE, HALO } style_t;

typedef struct {
    lv_timer_t *timer;
    style_t style;
    bool still;             /* drawn once with nothing to show */
} visual_t;

/* One of the pictures is shown at a time: what they show is kept once */
static int16_t s_samples[2 * EOS_SPECTRUM_SAMPLES], s_mono[EOS_SPECTRUM_SAMPLES];
static float s_bands[BANDS], s_peaks[BANDS], s_level[2];

static float fall(float now, float next) { return next > now ? next : now - FALL > next ? now - FALL : next; }

/* @return true when something is left to draw */
static bool listen(void)
{
    static float bands[BANDS];
    float level[2] = { 0, 0 };
    const bool heard = eos_player_samples(s_samples);
    if (heard) {
        float power[2] = { 0, 0 };
        for (int i = 0; i < EOS_SPECTRUM_SAMPLES; i++) {
            const float l = s_samples[2 * i] / 32768.0f, r = s_samples[2 * i + 1] / 32768.0f;
            power[0] += l * l;
            power[1] += r * r;
            s_mono[i] = (int16_t)((s_samples[2 * i] + s_samples[2 * i + 1]) / 2);
        }
        /* The rate barely moves the bands: 44100 for all */
        eos_spectrum(s_mono, 44100, bands, BANDS);
        for (int c = 0; c < 2; c++) {
            const float db = 10 * log10f(power[c] / EOS_SPECTRUM_SAMPLES + 1e-12f);
            level[c] = LV_CLAMP(0.0f, 1 + db / 48, 1.0f);
        }
    } else {
        memset(s_mono, 0, sizeof(s_mono));
        memset(bands, 0, sizeof(bands));
    }
    bool left = heard;
    for (int i = 0; i < BANDS; i++) {
        s_bands[i] = fall(s_bands[i], bands[i]);
        s_peaks[i] = LV_MAX(s_peaks[i] - PEAK_FALL, s_bands[i]);
        left |= s_peaks[i] > 0;
    }
    for (int c = 0; c < 2; c++) {
        s_level[c] = fall(s_level[c], level[c]);
        left |= s_level[c] > 0;
    }
    return left;
}

static void box(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t color, int radius)
{
    if (x2 < x1 || y2 < y1) return;
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = color;
    rect.radius = radius;
    const lv_area_t area = { x1, y1, x2, y2 };
    lv_draw_rect(layer, &rect, &area);
}

static void line(lv_layer_t *layer, int x1, int y1, int x2, int y2, int width, lv_color_t color)
{
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.color = color;
    dsc.width = width;
    dsc.round_start = dsc.round_end = true;
    dsc.p1 = (lv_point_precise_t){ x1, y1 };
    dsc.p2 = (lv_point_precise_t){ x2, y2 };
    lv_draw_line(layer, &dsc);
}

#define GREEN lv_color_hex(0x35c989)
#define YELLOW lv_color_hex(0xf2c14e)
#define RED lv_color_hex(0xe8604c)

static void draw_spectrum(lv_layer_t *layer, const lv_area_t *a)
{
    const int width = lv_area_get_width(a), height = lv_area_get_height(a), cap = LV_MAX(2, height / 40);
    for (int i = 0; i < BANDS; i++) {
        const int x1 = a->x1 + i * width / BANDS + 1, x2 = a->x1 + (i + 1) * width / BANDS - 2;
        const int tall = (int)(s_bands[i] * (height - cap - 1));
        /* Green, then yellow and red towards the top */
        const int first = LV_MIN(tall, height * 55 / 100), second = LV_MIN(tall, height * 80 / 100);
        box(layer, x1, a->y2 - first + 1, x2, a->y2, GREEN, 0);
        box(layer, x1, a->y2 - second + 1, x2, a->y2 - first, YELLOW, 0);
        box(layer, x1, a->y2 - tall + 1, x2, a->y2 - second, RED, 0);
        const int peak = (int)(s_peaks[i] * (height - cap - 1));
        if (peak > 0) box(layer, x1, a->y2 - peak - cap, x2, a->y2 - peak - 1, EOS_COLOR_TEXT, 0);
    }
}

static void draw_vu(lv_layer_t *layer, const lv_area_t *a)
{
    const int width = lv_area_get_width(a), height = lv_area_get_height(a), segments = 32;
    for (int c = 0; c < 2; c++) {
        const int y1 = a->y1 + height * (c ? 55 : 15) / 100, y2 = y1 + height * 30 / 100;
        const int lit = (int)(s_level[c] * segments + 0.5f);
        for (int i = 0; i < segments; i++) {
            const lv_color_t color = i < segments * 65 / 100 ? GREEN : i < segments * 85 / 100 ? YELLOW : RED;
            const int x1 = a->x1 + 12 + i * (width - 24) / segments, x2 = a->x1 + 12 + (i + 1) * (width - 24) / segments - 5;
            box(layer, x1, y1, x2, y2, i < lit ? color : lv_color_mix(color, EOS_COLOR_BACKGROUND, 40), 3);
        }
    }
}

static void draw_wave(lv_layer_t *layer, const lv_area_t *a)
{
    const int width = lv_area_get_width(a), middle = a->y1 + lv_area_get_height(a) / 2, half = lv_area_get_height(a) / 2 - 3;
    int x = a->x1, y = middle - s_mono[0] * half / 32768;
    for (int i = 1; i < POINTS; i++) {
        const int nx = a->x1 + i * (width - 1) / (POINTS - 1), ny = middle - s_mono[i * EOS_SPECTRUM_SAMPLES / POINTS] * half / 32768;
        line(layer, x, y, nx, ny, 3, EOS_COLOR_ACCENT);
        x = nx;
        y = ny;
    }
}

/* The spectrum round a disc that beats with the low notes, the same on both sides */
static void draw_halo(lv_layer_t *layer, const lv_area_t *a)
{
    const int cx = (a->x1 + a->x2) / 2, cy = (a->y1 + a->y2) / 2, outer = lv_area_get_height(a) / 2 - 4;
    const float bass = (s_bands[0] + s_bands[1] + s_bands[2] + s_bands[3]) / 4;
    const int inner = (int)(outer * (0.25f + 0.15f * bass));
    for (int i = 0; i < 2 * BANDS; i++) {
        const int band = i < BANDS ? i : 2 * BANDS - 1 - i;
        const int angle = 90 + i * 360 / (2 * BANDS) + 180 / (2 * BANDS);       /* the low notes at the bottom */
        const int cosine = lv_trigo_sin(angle + 90), sine = lv_trigo_sin(angle);
        const int from = inner + 6, to = from + 2 + (int)(s_bands[band] * (outer - from - 2));
        line(layer, cx + cosine * from / 32767, cy + sine * from / 32767, cx + cosine * to / 32767, cy + sine * to / 32767,
             LV_MAX(2, outer / 30), lv_color_hsv_to_rgb((uint16_t)(band * 300 / BANDS), 75, 100));
    }
    box(layer, cx - inner, cy - inner, cx + inner, cy + inner, lv_color_mix(EOS_COLOR_ACCENT, EOS_COLOR_BACKGROUND, 80 + (int)(175 * bass)), LV_RADIUS_CIRCLE);
}

static void draw(lv_event_t *event)
{
    const visual_t *visual = lv_event_get_user_data(event);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_target_obj(event), &area);
    if (visual->style == VU) draw_vu(layer, &area);
    else if (visual->style == WAVE) draw_wave(layer, &area);
    else if (visual->style == HALO) draw_halo(layer, &area);
    else draw_spectrum(layer, &area);
}

static void tick(lv_timer_t *timer)
{
    lv_obj_t *object = lv_timer_get_user_data(timer);
    visual_t *visual = lv_obj_get_user_data(object);
    if (lv_obj_is_hidden(object)) return;
    const bool moving = listen();
    if (moving || !visual->still) lv_obj_invalidate(object);
    visual->still = !moving;
}

static void forget(lv_event_t *event)
{
    visual_t *visual = lv_event_get_user_data(event);
    lv_timer_delete(visual->timer);
    lv_free(visual);
}

lv_obj_t *eos_ui_visual(lv_obj_t *parent, int width, int height, int style)
{
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_size(object, width, height);
    lv_obj_set_scrollable(object, false);
    lv_obj_set_clickable(object, true);
    visual_t *visual = lv_malloc_zeroed(sizeof(*visual));
    if (!visual) return object;
    visual->style = style;
    visual->timer = lv_timer_create(tick, PERIOD_MS, object);
    lv_obj_set_user_data(object, visual);
    lv_obj_add_event_cb(object, draw, LV_EVENT_DRAW_MAIN_END, visual);
    lv_obj_add_event_cb(object, forget, LV_EVENT_DELETE, visual);
    return object;
}

void eos_ui_visual_style(lv_obj_t *object, int style)
{
    visual_t *visual = lv_obj_get_user_data(object);
    if (!visual) return;
    visual->style = style;
    lv_obj_invalidate(object);
}
