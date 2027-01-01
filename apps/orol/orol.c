/*
 * Orol ("eagle"): flying over mountains, on the ESP32-P4 boards. Aerobatics: a course of rings that winds through the
 * valleys, against the clock or not; flying low brings points, touching the ground costs time. The picture is made by
 * the app (land.c, draw.c, eagle.c) and enlarged to the display by the pixel accelerator (eos_gfx_frame()).
 *
 * Touch: left or right of the middle to turn, above or below to dive or climb. The top right corner, Esc or B: back
 * to the title, then out.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "orol.h"
#include "eos_app.h"
#include "eos_gfx.h"
#include "eos_input.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RINGS 12
#define RADIUS 7.0f             /* of a ring, in cells */
#define AHEAD 12.0f             /* Orol flies this far in front of the eye */
#define BELOW 6.0f              /* and this far below it */
#define SPEED 38.0f             /* cells a second, flying level */
#define BEST "orol_best"

typedef struct { float x, y, height; } ring_t;
typedef enum { TITLE, RACE, FREE, DONE } state_t;

static ring_t s_rings[RINGS];
static view_t s_view;
static state_t s_state;
static int s_next, s_missed, s_points, s_best;
static float s_time, s_turn, s_climb, s_flap, s_hit, s_message_time;
static char s_message[24];

/* Each ring a little further, turned towards the lowest ground: the course follows the valleys */
static void make_course(void)
{
    float x = 100, y = 100, heading = 0.6f;
    for (int i = 0; i < RINGS; i++) {
        float best = 1e9f, chosen = heading;
        for (int k = -3; k <= 3; k++) {
            const float to = heading + k * 0.25f;
            float rough = fabsf((float)k) * 3 + (esp_random() % 12);
            for (int d = 20; d <= 70; d += 10) rough += land_height(x + cosf(to) * d, y + sinf(to) * d) / 6.0f;
            if (rough < best) {
                best = rough;
                chosen = to;
            }
        }
        heading = chosen;
        x += cosf(heading) * 70;
        y += sinf(heading) * 70;
        s_rings[i] = (ring_t){ x, y, land_height(x, y) + 16 };
    }
}

static void start(state_t state)
{
    s_state = state;
    s_view = (view_t){ .x = 100, .y = 100, .height = land_height(100, 100) + 60, .heading = 0.6f };
    s_next = s_missed = s_points = 0;
    s_time = s_turn = s_climb = s_hit = s_message_time = 0;
    if (state != TITLE) make_course();
}

static void say(const char *text)
{
    snprintf(s_message, sizeof(s_message), "%s", text);
    s_message_time = 1.4f;
}

static void fly(float want_turn, float want_climb, float elapsed)
{
    const float ease = 1 - powf(0.02f, elapsed);
    s_turn += (want_turn - s_turn) * ease;
    s_climb += (want_climb - s_climb) * ease;
    s_view.heading += s_turn * 1.5f * elapsed;
    s_view.roll = s_turn * 0.24f;
    s_view.pitch = -s_climb * 55;
    /* Faster diving, slower climbing, slower still after a knock */
    const float speed = SPEED * (1 - 0.3f * s_climb) * (s_hit > 0 ? 0.45f : 1);
    s_view.x += cosf(s_view.heading) * speed * elapsed;
    s_view.y += sinf(s_view.heading) * speed * elapsed;
    s_view.height += s_climb * 55 * elapsed;

    const float x = s_view.x + cosf(s_view.heading) * AHEAD, y = s_view.y + sinf(s_view.heading) * AHEAD;
    const float eagle = s_view.height - BELOW, ground = land_height(x, y);
    const float clear = eagle - ground;
    if (clear < 2) {
        s_view.height = ground + BELOW + 8;
        if (s_hit <= 0 && s_state != TITLE) {
            say(s_state == RACE ? "CHOC ! +3 S" : "CHOC !");
            if (s_state == RACE) s_time += 3;
        }
        s_hit = 1.2f;
    } else if (clear < 12 && s_hit <= 0 && (s_state == RACE || s_state == FREE)) {
        s_points += (int)((12 - clear) * elapsed * 20) + 1;
    }
    if (s_view.height > 330) s_view.height = 330;
    s_hit -= elapsed;
    s_message_time -= elapsed;
    if (s_state == TITLE) {
        /* On its own: over the ground, turning slowly */
        s_view.height += (ground + 45 - s_view.height) * ease;
        return;
    }
    if (s_state == DONE) return;
    s_time += elapsed;

    /* Through the next ring, or past it */
    if (s_next < RINGS) {
        const ring_t *ring = &s_rings[s_next];
        float dx = ring->x - x, dy = ring->y - y;
        const float forward = dx * cosf(s_view.heading) + dy * sinf(s_view.heading);
        const float side = -dx * sinf(s_view.heading) + dy * cosf(s_view.heading);
        const float up = (ring->height - eagle) * 0.55f;
        const float away = sqrtf(side * side + up * up);
        const bool through = fabsf(forward) < 3 && away < RADIUS;
        if (through || (forward < -3 && fabsf(side) < 40)) {
            if (through) {
                s_points += 100;
                say("ANNEAU !");
            } else {
                s_missed++;
                if (s_state == RACE) s_time += 5;
                say(s_state == RACE ? "MANQUE ! +5 S" : "MANQUE !");
            }
            s_next++;
        }
    }
    if (s_next == RINGS) {
        if (s_state == FREE) {
            make_course();
            s_next = 0;
            return;
        }
        const int hundredths = (int)(s_time * 100);
        if (!s_best || hundredths < s_best) {
            s_best = hundredths;
            char text[12];
            snprintf(text, sizeof(text), "%d", hundredths);
            eos_config_set(BEST, text);
        }
        s_state = DONE;
    }
}

/* ---- The picture ---- */

typedef struct { float x, y, depth, radius; uint16_t colour; } mark_t;

static void picture(void)
{
    mark_t marks[MARKS];
    float depths[MARKS];
    int count = 0;
    const float sine = sinf(s_view.heading), cosine = cosf(s_view.heading);
    float next_side = 0;
    bool next_seen = false;
    for (int i = s_next; s_state != TITLE && i < RINGS && i < s_next + MARKS - 1; i++) {
        const float dx = s_rings[i].x - s_view.x, dy = s_rings[i].y - s_view.y;
        const float depth = dx * cosine + dy * sine, side = -dx * sine + dy * cosine;
        if (i == s_next) next_side = side;
        if (depth < 4 || depth > 400) continue;
        const float x = WIDTH / 2 + side / depth * FOCAL;
        const float y = HEIGHT / 2 + s_view.pitch + s_view.roll * (x - WIDTH / 2) + (s_rings[i].height - s_view.height) * FOCAL_UP / depth;
        const float radius = RADIUS * FOCAL / depth;
        if (i == s_next) next_seen = x > 0 && x < WIDTH;
        marks[count] = (mark_t){ x, y, depth, radius, i == s_next ? EOS_RGB(255, 196, 40) : EOS_RGB(232, 240, 255) };
        count++;
    }
    /* From the nearest */
    for (int i = 1; i < count; i++) {
        for (int j = i; j > 0 && marks[j].depth < marks[j - 1].depth; j--) {
            const mark_t keep = marks[j];
            marks[j] = marks[j - 1];
            marks[j - 1] = keep;
        }
    }
    for (int i = 0; i < count; i++) depths[i] = marks[i].depth;
    land_render(&s_view, depths, count);
    for (int i = count - 1; i >= 0; i--) {
        draw_ring(marks[i].x, marks[i].y, marks[i].radius, marks[i].radius * 0.82f - 1, marks[i].colour, g_hidden[i]);
    }

    eagle_draw(WIDTH / 2 + s_turn * 36, 76 + s_climb * 20, s_turn * 0.65f, sinf(s_flap) * (0.35f + 0.45f * (s_climb > 0 ? s_climb : 0)));

    /* Which way to the next ring when it is out of sight */
    if ((s_state == RACE || s_state == FREE) && !next_seen) {
        const float side = next_side < 0 ? -1 : 1, x = WIDTH / 2 + side * 220;
        const point_t arrow[] = { { x + side * 22, 165 }, { x - side * 8, 185 }, { x - side * 8, 145 } };
        draw_shape(arrow, 3, EOS_RGB(255, 196, 40));
    }
}

static void centred(int y, int size, uint16_t colour, const char *text) { draw_text(WIDTH / 2 - text_width(size, text) / 2, y, size, colour, text); }

static void stopwatch(char *out, size_t size, int hundredths) { snprintf(out, size, "%d:%02d.%02d", hundredths / 6000, hundredths / 100 % 60, hundredths % 100); }

/* The buttons of the title and of the end, in pixels of the picture from its top */
static const struct { int x, y, w, h; } s_left = { 46, 190, 200, 52 }, s_right = { 266, 190, 200, 52 };

static void button(int which, const char *text)
{
    const int x = which ? s_right.x : s_left.x;
    draw_shade(x, s_left.y, s_left.w, s_left.h);
    draw_text(x + s_left.w / 2 - text_width(3, text) / 2, s_left.y + 16, 3, EOS_WHITE, text);
}

static void words(int rate)
{
    char text[40], time[16];
    const uint16_t gold = EOS_RGB(255, 204, 60);
    if (s_state == TITLE) {
        centred(46, 10, gold, "OROL");
        centred(126, 2, EOS_WHITE, "AU-DESSUS DES TATRAS");
        button(0, "CHRONO");
        button(1, "VOL LIBRE");
        if (s_best) {
            stopwatch(time, sizeof(time), s_best);
            snprintf(text, sizeof(text), "RECORD %s", time);
            centred(262, 2, EOS_WHITE, text);
        }
    } else if (s_state == DONE) {
        draw_shade(60, 30, 392, 140);
        centred(44, 4, gold, (int)(s_time * 100) <= s_best ? "RECORD !" : "ARRIVE !");
        stopwatch(time, sizeof(time), (int)(s_time * 100));
        centred(88, 5, EOS_WHITE, time);
        snprintf(text, sizeof(text), "ANNEAUX %d/%d   POINTS %d", RINGS - s_missed, RINGS, s_points);
        centred(140, 2, EOS_WHITE, text);
        button(0, "REJOUER");
        button(1, "TITRE");
    } else {
        if (s_state == RACE) {
            stopwatch(time, sizeof(time), (int)(s_time * 100));
            draw_text(10, 10, 3, EOS_WHITE, time);
        }
        snprintf(text, sizeof(text), "%d/%d", s_next, RINGS);
        centred(10, 3, gold, text);
        snprintf(text, sizeof(text), "%d", s_points);
        draw_text(WIDTH - 52 - text_width(3, text), 10, 3, EOS_WHITE, text);
        draw_text(WIDTH - 28, 10, 3, EOS_WHITE, "X");
        if (s_message_time > 0) centred(60, 3, s_hit > 0 ? EOS_RGB(255, 100, 80) : gold, s_message);
    }
    snprintf(text, sizeof(text), "%d", rate);
    draw_text(6, HEIGHT - 10, 1, EOS_WHITE, text);
}

static bool in(int x, int y, int which)
{
    const int left = which ? s_right.x : s_left.x;
    return x >= left && x < left + s_left.w && y >= s_left.y && y < s_left.y + s_left.h;
}

static int orol_main(int argc, char **argv)
{
    uint16_t *frame = malloc(WIDTH * HEIGHT * sizeof(*frame));
    if (frame) printf("orol: making the mountains...\n");
    if (!frame || !land_start(frame) || eos_gfx_begin() != ESP_OK) {
        printf("orol: not enough memory, or no display\n");
        land_end();
        free(frame);
        return 1;
    }
    draw_to(frame);
    char kept[12];
    s_best = eos_config_get(BEST, kept, sizeof(kept)) == ESP_OK ? atoi(kept) : 0;
    start(TITLE);

    int64_t last = esp_timer_get_time(), since = last, touched = 0;
    int frames = 0, rate = 0;
    bool down = false;          /* the finger was on the screen */
    int px = 0, py = 0;
    for (;;) {
        const int64_t now = esp_timer_get_time();
        float elapsed = (now - last) / 1e6f;
        if (elapsed > 0.1f) elapsed = 0.1f;
        last = now;

        int tx, ty;
        bool leave = false;
        float want_turn = 0, want_climb = 0;
        const bool touching = eos_touch_read(&tx, &ty);
        const bool tapped = touching && !down;      /* just put down */
        down = touching;
        if (touching) {
            touched = now;
            /* In pixels of the picture */
            px = tx * WIDTH / eos_gfx_width();
            py = ty * HEIGHT / eos_gfx_height();
            if (px > WIDTH - 44 && py < 44) leave = tapped;
            else {
                want_turn = (px - WIDTH / 2) / (WIDTH / 2.6f);
                want_climb = (py - HEIGHT / 2) / (HEIGHT / 2.6f);       /* pull down to climb */
                want_turn = want_turn > 1 ? 1 : want_turn < -1 ? -1 : want_turn;
                want_climb = want_climb > 1 ? 1 : want_climb < -1 ? -1 : want_climb;
            }
        }
        eos_key_t key;
        /* A finger held down also sends this key: only a real button or key counts */
        if (eos_key_read(&key, 0) && key == EOS_KEY_BACK && now - touched > 500000) leave = true;
        if (leave) {
            if (s_state == TITLE) break;
            start(TITLE);
        } else if (tapped && (s_state == TITLE || (s_state == DONE && s_message_time < 0))) {
            if (in(px, py, 0)) start(RACE);
            else if (in(px, py, 1)) start(s_state == TITLE ? FREE : TITLE);
        }
        if (s_state == TITLE) {
            want_turn = 0.25f * sinf(now / 3e6f);
            want_climb = 0;
        } else if (s_state == DONE) {
            want_turn = want_climb = 0;
        }
        fly(want_turn, want_climb, elapsed);
        s_flap += elapsed * (s_climb > 0.2f ? 11 : 5);

        picture();
        words(rate);
        if (eos_gfx_frame(frame, WIDTH, HEIGHT) != ESP_OK) {
            printf("orol: this display cannot be filled this way\n");
            break;
        }
        frames++;
        if (now - since >= 2000000) {
            rate = (int)(frames * 1000000LL / (now - since));
            printf("orol: %d images/s\n", rate);
            since = now;
            frames = 0;
        }
        vTaskDelay(1);
    }
    eos_gfx_end();
    land_end();
    free(frame);
    return 0;
}

EOS_APP(orol_main)
