/*
 * Orol ("eagle"): flying over mountains, on the ESP32-P4 boards. Aerobatics: a course of rings that winds through the
 * valleys, against the clock or not; flying low brings points, touching the ground costs time. The picture is made by
 * the app (land.c, draw.c, eagle.c) and enlarged to the display by the pixel accelerator (eos_gfx_frame()).
 *
 * The stick is where the finger lands: the movement from there steers. With two thumbs, the left one climbs (up) and
 * dives, the right one turns; or one finger does both. The top right corner, Esc or B: back to the title, then out.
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
#define RADIUS 13.0f             /* of a ring, in cells */
#define AHEAD 12.0f             /* Orol flies this far in front of the eye */
#define BELOW 6.0f              /* and this far below it */
#define SPEED 30.0f             /* cells a second, flying level */
#define BEST "orol_best"
#define CONTROLS "orol_keys"
#define UPDOWN "orol_updown"
#define MOOD "orol_mood"
#define SPARKS 60
#define TRAVEL 60.0f            /* pixels of the picture from where the finger landed to the stick's end */

typedef struct { float x, y, height; } ring_t;
typedef enum { TITLE, RACE, FREE, DONE } state_t;

static ring_t s_rings[RINGS];
static view_t s_view;
static state_t s_state;
static int s_next, s_missed, s_points, s_best;
static float s_time, s_turn, s_climb, s_flap, s_hit, s_message_time;
static char s_message[24];
static bool s_one_finger = true, s_inverted;      /* inverted: a push forward dives, as in a plane */
static int s_mood = 1;
static float s_clock;                               /* seconds since the start of the app */
static int64_t s_land_us, s_scenery_us;             /* spent drawing, since the last report */
static struct { float x, y, dx, dy, life; } s_sparks[SPARKS];
static const char *const s_mood_names[] = { "AUBE", "PLEIN JOUR", "SOIR", "HIVER" };
/* The two sticks: the left one, or the only one, then the right one */
static struct { bool down; int x, y, from_x, from_y; } s_stick[2];

/* Each ring a little further, turned towards the lowest ground: the course follows the valleys */
static void make_course(void)
{
    float x = 100, y = 100, heading = 0.6f;
    for (int i = 0; i < RINGS; i++) {
        float best = 1e9f, chosen = heading;
        for (int k = -2; k <= 2; k++) {
            const float to = heading + k * 0.18f;
            float rough = fabsf((float)k) * 5 + (esp_random() % 10);
            for (int d = 20; d <= 80; d += 10) rough += land_height(x + cosf(to) * d, y + sinf(to) * d) / 7.0f;
            if (rough < best) {
                best = rough;
                chosen = to;
            }
        }
        heading = chosen;
        x += cosf(heading) * 80;
        y += sinf(heading) * 80;
        /* Seen from the one before: above the ground of the last half of the way, too */
        float top = 0;
        for (int back = 0; back <= 40; back += 5) {
            const float h = land_height(x - cosf(heading) * back, y - sinf(heading) * back);
            if (h > top) top = h;
        }
        s_rings[i] = (ring_t){ x, y, top + 17 };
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

/* A burst round the eagle, as it goes through a ring */
static void burst(void)
{
    for (int i = 0; i < SPARKS; i++) {
        const float angle = (esp_random() % 6283) / 1000.0f, speed = 60 + esp_random() % 240;
        s_sparks[i].x = WIDTH / 2 + cosf(angle) * 30;
        s_sparks[i].y = 110 + sinf(angle) * 30;
        s_sparks[i].dx = cosf(angle) * speed;
        s_sparks[i].dy = sinf(angle) * speed;
        s_sparks[i].life = 0.4f + (esp_random() % 500) / 1000.0f;
    }
}

static void fly(float want_turn, float want_climb, float elapsed)
{
    const float ease = 1 - powf(0.005f, elapsed);
    s_turn += (want_turn - s_turn) * ease;
    s_climb += (want_climb - s_climb) * ease;
    s_view.heading += s_turn * 1.25f * elapsed;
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
    /* Help: lifts away from a slope that comes close, when nothing asks to dive */
    if (clear < 9 && want_climb > -0.2f) s_view.height += (9 - clear) * 3 * elapsed;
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
        /* Help: a ring that is nearly in line draws the eagle to its middle */
        if (forward > 0 && forward < 60 && away < RADIUS * 2.8f) {
            const float pull = 2.2f * elapsed;
            s_view.x += -sinf(s_view.heading) * side * pull;
            s_view.y += cosf(s_view.heading) * side * pull;
            s_view.height += (ring->height - eagle) * pull;
        }
        const bool through = fabsf(forward) < 3 && away < RADIUS * 1.15f;
        if (through || (forward < -3 && fabsf(side) < 40)) {
            if (through) {
                s_points += 100;
                say("ANNEAU !");
                burst();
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

/* The rings ahead, from the farthest; the next one glows, and shows through the mountains */
static bool draw_rings(float *next_side)
{
    bool seen = false;
    const float sine = sinf(s_view.heading), cosine = cosf(s_view.heading);
    for (int i = s_next + 2; i >= s_next; i--) {
        if (i >= RINGS) continue;
        const ring_t *ring = &s_rings[i];
        if (i == s_next) *next_side = -(ring->x - s_view.x) * sine + (ring->y - s_view.y) * cosine;
        float x, y, depth;
        if (!land_project(&s_view, ring->x, ring->y, ring->height, &x, &y, &depth)) continue;
        const float radius = RADIUS * FOCAL / depth;
        const int16_t *hidden = land_hidden(depth);
        if (i == s_next) {
            seen = x > 0 && x < WIDTH;
            const float pulse = 0.5f + 0.5f * sinf(s_clock * 7);
            draw_ring(x, y, radius * (1.12f + 0.08f * pulse) + 2, radius * 0.9f, EOS_RGB(255, 210, 80), 6 + (int)(6 * pulse), hidden);
            draw_ring(x, y, radius * 0.94f, radius * 0.94f - 2, EOS_RGB(255, 226, 140), 22, NULL);
            draw_ring(x, y, radius, radius * 0.82f - 1, EOS_RGB(255, 188, 30), 32, hidden);
            draw_ring(x, y, radius * 0.95f, radius * 0.89f, EOS_RGB(255, 244, 190), 32, hidden);
        } else {
            draw_ring(x, y, radius, radius * 0.84f - 1, EOS_RGB(232, 240, 255), 26, hidden);
        }
    }
    return seen;
}

static void picture(float elapsed)
{
    const int64_t start = esp_timer_get_time();
    land_render(&s_view, s_clock);
    const int64_t drawn = esp_timer_get_time();
    scenery_draw(&s_view, s_mood);
    s_land_us += drawn - start;
    s_scenery_us += esp_timer_get_time() - drawn;

    float next_side = 0;
    bool next_seen = false;
    if (s_state != TITLE) next_seen = draw_rings(&next_side);

    /* The shadow of the eagle, on the ground under it */
    const float ex = s_view.x + cosf(s_view.heading) * AHEAD, ey = s_view.y + sinf(s_view.heading) * AHEAD;
    float sx, sy, depth;
    if (land_project(&s_view, ex, ey, land_height(ex, ey), &sx, &sy, &depth)) {
        const float clear = s_view.height - BELOW - land_height(ex, ey);
        if (clear < 40) draw_glow(WIDTH / 2 + s_turn * 36, sy, 4 * FOCAL / depth, 1.1f * FOCAL / depth, EOS_BLACK, (int)(13 - clear / 4), NULL);
    }

    /* Lines that rush past in a dive */
    if (s_climb < -0.3f) {
        for (int i = 0; i < 18; i++) {
            const float angle = (esp_random() % 6283) / 1000.0f, far = 130 + esp_random() % 120, length = 18 + 50 * -s_climb;
            const float c = cosf(angle), s = sinf(angle);
            const point_t line[] = { { WIDTH / 2 + c * far, HEIGHT / 2 + s * far }, { WIDTH / 2 + c * (far + length) - s, HEIGHT / 2 + s * (far + length) + c },
                                     { WIDTH / 2 + c * (far + length) + s, HEIGHT / 2 + s * (far + length) - c } };
            draw_shape(line, 3, EOS_RGB(230, 240, 255), NULL);
        }
    }

    const float sun = sinf(3.927f - s_view.heading);        /* the sun is in the north west */
    eagle_draw(WIDTH / 2 + s_turn * 36, 76 + s_climb * 20, s_turn * 0.65f, sinf(s_flap) * (0.35f + 0.45f * (s_climb > 0 ? s_climb : 0)), sun);

    /* The air drawn into trails by the ends of the wings, in the turns */
    const float hard = fabsf(s_turn) - 0.3f;
    if (hard > 0) {
        point_t tips[2];
        eagle_tips(&tips[0], &tips[1]);
        for (int t = 0; t < 2; t++) {
            for (int k = 1; k <= 7; k++) {
                draw_glow(tips[t].x - s_turn * k * k * 0.9f, tips[t].y - k * 5, 2.5f + k * 0.4f, 1.5f + k * 0.2f, EOS_WHITE, (int)(hard * (24 - k * 3)), NULL);
            }
        }
    }

    for (int i = 0; i < SPARKS; i++) {
        if (s_sparks[i].life <= 0) continue;
        s_sparks[i].life -= elapsed;
        s_sparks[i].x += s_sparks[i].dx * elapsed;
        s_sparks[i].y += s_sparks[i].dy * elapsed;
        s_sparks[i].dy -= 160 * elapsed;
        const float size = 1 + 3.5f * s_sparks[i].life;
        draw_glow(s_sparks[i].x, s_sparks[i].y, size, size, i & 1 ? EOS_RGB(255, 210, 60) : EOS_RGB(255, 250, 200), 30, NULL);
    }

    /* Which way to the next ring when it is out of sight */
    if ((s_state == RACE || s_state == FREE) && !next_seen) {
        const float side = next_side < 0 ? -1 : 1, x = WIDTH / 2 + side * 220;
        const point_t arrow[] = { { x + side * 22, 165 }, { x - side * 8, 185 }, { x - side * 8, 145 } };
        draw_shape(arrow, 3, EOS_RGB(255, 196, 40), NULL);
    }
}

static void centred(int y, int size, uint16_t colour, const char *text) { draw_text(WIDTH / 2 - text_width(size, text) / 2, y, size, colour, text); }

static void stopwatch(char *out, size_t size, int hundredths) { snprintf(out, size, "%d:%02d.%02d", hundredths / 6000, hundredths / 100 % 60, hundredths % 100); }

/* The buttons of the title and of the end, in pixels of the picture from its top */
static const struct { int x, y, w, h; } s_left = { 46, 172, 200, 48 }, s_right = { 266, 172, 200, 48 }, s_controls = { 46, 230, 200, 28 }, s_updown = { 266, 230, 200, 28 }, s_mood_button = { 106, 262, 300, 28 };

static void button(int which, const char *text)
{
    const int x = which ? s_right.x : s_left.x;
    draw_shade(x, s_left.y, s_left.w, s_left.h);
    draw_text(x + s_left.w / 2 - text_width(3, text) / 2, s_left.y + 14, 3, EOS_WHITE, text);
}

static void words(int rate)
{
    char text[40], time[16];
    const uint16_t gold = EOS_RGB(255, 204, 60);
    if (s_state == TITLE) {
        centred(36, 10, gold, "OROL");
        centred(116, 2, EOS_WHITE, "AU-DESSUS DES TATRAS");
        centred(146, 1, EOS_WHITE, s_one_finger ? "GLISSE POUR PILOTER" : "GAUCHE: MONTER   DROITE: TOURNER");
        button(0, "CHRONO");
        button(1, "VOL LIBRE");
        draw_shade(s_controls.x, s_controls.y, s_controls.w, s_controls.h);
        draw_text(s_controls.x + s_controls.w / 2 - text_width(2, s_one_finger ? "1 DOIGT" : "2 POUCES") / 2, s_controls.y + 7, 2, gold, s_one_finger ? "1 DOIGT" : "2 POUCES");
        draw_shade(s_updown.x, s_updown.y, s_updown.w, s_updown.h);
        draw_text(s_updown.x + s_updown.w / 2 - text_width(2, s_inverted ? "HAUT: PIQUE" : "HAUT: MONTE") / 2, s_updown.y + 7, 2, gold, s_inverted ? "HAUT: PIQUE" : "HAUT: MONTE");
        draw_shade(s_mood_button.x, s_mood_button.y, s_mood_button.w, s_mood_button.h);
        snprintf(text, sizeof(text), "AMBIANCE: %s", s_mood_names[s_mood]);
        centred(s_mood_button.y + 7, 2, gold, text);
        if (s_best) {
            stopwatch(time, sizeof(time), s_best);
            snprintf(text, sizeof(text), "RECORD %s", time);
            centred(8, 2, EOS_WHITE, text);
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

/* A dead middle, and gentle near it */
static float curve(int from, int to)
{
    float v = (to - from) / TRAVEL;
    v = v > 1 ? 1 : v < -1 ? -1 : v;
    if (v > -0.08f && v < 0.08f) return 0;
    return v * (0.45f + 0.55f * fabsf(v));
}

/* Each stick stays where its finger landed, until it leaves */
static void stick(int which, bool down, int x, int y)
{
    if (down && !s_stick[which].down) {
        s_stick[which].from_x = x;
        s_stick[which].from_y = y;
    }
    s_stick[which].down = down;
    s_stick[which].x = x;
    s_stick[which].y = y;
}

static void show_sticks(void)
{
    for (int i = 0; i < 2; i++) {
        if (!s_stick[i].down) continue;
        draw_ring(s_stick[i].from_x, HEIGHT - s_stick[i].from_y, 22, 20, EOS_WHITE, 20, NULL);
        draw_ring(s_stick[i].x, HEIGHT - s_stick[i].y, 9, 0, EOS_RGB(255, 204, 60), 24, NULL);
    }
}

static int orol_main(int argc, char **argv)
{
    /* Two pictures: one is drawn while the accelerator shows the other */
    uint16_t *frames_of[2] = { malloc(WIDTH * HEIGHT * sizeof(uint16_t)), malloc(WIDTH * HEIGHT * sizeof(uint16_t)) };
    uint16_t *frame = frames_of[1] ? frames_of[0] : NULL;
    int drawing = 0;
    if (frame) printf("orol: making the mountains...\n");
    if (!frame || !land_start(frame) || eos_gfx_begin() != ESP_OK) {
        printf("orol: not enough memory, or no display\n");
        land_end();
        free(frames_of[0]);
        free(frames_of[1]);
        return 1;
    }
    draw_to(frame);
    char kept[12];
    s_best = eos_config_get(BEST, kept, sizeof(kept)) == ESP_OK ? atoi(kept) : 0;
    s_one_finger = !(eos_config_get(CONTROLS, kept, sizeof(kept)) == ESP_OK && kept[0] == '2');
    s_inverted = eos_config_get(UPDOWN, kept, sizeof(kept)) == ESP_OK && kept[0] == '1';
    if (eos_config_get(MOOD, kept, sizeof(kept)) == ESP_OK) s_mood = (kept[0] - '0') & 3;
    land_mood(s_mood);
    scenery_start();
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
        }
        /* Which finger is on which side */
        bool on[2] = { false, false };
        int at_x[2] = { 0 }, at_y[2] = { 0 };
        int more_x, more_y;
        const bool second = eos_touch_read_second(&more_x, &more_y);
        for (int finger = 0; finger < 2; finger++) {
            if (finger ? !second : !touching) continue;
            const int x = finger ? more_x * WIDTH / eos_gfx_width() : px, y = finger ? more_y * HEIGHT / eos_gfx_height() : py;
            if (x > WIDTH - 44 && y < 44) continue;
            const int side = s_one_finger ? 0 : x >= WIDTH / 2;
            if (on[side]) continue;
            on[side] = true;
            at_x[side] = x;
            at_y[side] = y;
        }
        const bool flying = s_state == RACE || s_state == FREE;
        for (int side = 0; side < 2; side++) stick(side, flying && on[side], at_x[side], at_y[side]);
        if (s_stick[0].down) {
            want_climb = (s_inverted ? 1 : -1) * curve(s_stick[0].from_y, s_stick[0].y);       /* picture y goes down */
            if (s_one_finger) want_turn = curve(s_stick[0].from_x, s_stick[0].x);
        }
        if (s_stick[1].down) want_turn = curve(s_stick[1].from_x, s_stick[1].x);
        eos_key_t key;
        /* A finger held down also sends this key: only a real button or key counts */
        if (eos_key_read(&key, 0) && key == EOS_KEY_BACK && now - touched > 500000) leave = true;
        if (leave) {
            if (s_state == TITLE) break;
            start(TITLE);
        } else if (tapped && (s_state == TITLE || (s_state == DONE && s_message_time < 0))) {
            if (s_state == TITLE && px >= s_mood_button.x && px < s_mood_button.x + s_mood_button.w && py >= s_mood_button.y && py < s_mood_button.y + s_mood_button.h) {
                s_mood = (s_mood + 1) & 3;
                land_mood(s_mood);
                const char text[2] = { (char)('0' + s_mood) };
                eos_config_set(MOOD, text);
            } else if (s_state == TITLE && px >= s_controls.x && px < s_controls.x + s_controls.w && py >= s_controls.y && py < s_controls.y + s_controls.h) {
                s_one_finger = !s_one_finger;
                eos_config_set(CONTROLS, s_one_finger ? "1" : "2");
            } else if (s_state == TITLE && px >= s_updown.x && px < s_updown.x + s_updown.w && py >= s_updown.y && py < s_updown.y + s_updown.h) {
                s_inverted = !s_inverted;
                eos_config_set(UPDOWN, s_inverted ? "1" : "0");
            } else if (in(px, py, 0)) start(RACE);
            else if (in(px, py, 1)) start(s_state == TITLE ? FREE : TITLE);
        }
        if (s_state == TITLE) {
            want_turn = 0.25f * sinf(now / 3e6f);
            want_climb = 0;
        } else if (s_state == DONE) {
            want_turn = want_climb = 0;
        }
        fly(want_turn, want_climb, elapsed);
        s_clock += elapsed;
        s_flap += elapsed * (s_climb > 0.2f ? 11 : 5);

        frame = frames_of[drawing ^= 1];
        land_target(frame);
        draw_to(frame);
        picture(elapsed);
        show_sticks();
        words(rate);
        if (eos_gfx_frame(frame, WIDTH, HEIGHT) != ESP_OK) {
            printf("orol: this display cannot be filled this way\n");
            break;
        }
        frames++;
        if (now - since >= 2000000) {
            rate = (int)(frames * 1000000LL / (now - since));
            printf("orol: %d images/s, ground %d ms, things %d ms\n", rate, (int)(s_land_us / frames / 1000), (int)(s_scenery_us / frames / 1000));
            s_land_us = s_scenery_us = 0;
            since = now;
            frames = 0;
        }
        if (!(frames & 31)) vTaskDelay(1);        /* the system's turn: a tick lasts 10 ms, too long for each image */
    }
    eos_gfx_end();
    land_end();
    free(frames_of[0]);
    free(frames_of[1]);
    return 0;
}

EOS_APP(orol_main)
