/*
 * Snake: an example of an app that draws.
 *
 * Arrows or gamepad: the direction. Front buttons: left and right turn, the middle one pauses.
 * Held down, or Esc or B: quit.
 */
#include <string.h>
#include "eos_app.h"
#include "eos_gfx.h"
#include "eos_input.h"
#include "esp_random.h"
#include "esp_timer.h"

#define CELL s_cell
#define TOP 24
#define MAX_COLUMNS 40
#define MAX_ROWS 37          /* a 320x480 display in portrait */
#define FIRST_STEP_MS 220
#define LAST_STEP_MS 80

#define BACKGROUND EOS_RGB(16, 21, 20)
#define WALL EOS_RGB(60, 78, 73)
#define SNAKE EOS_RGB(43, 176, 138)
#define HEAD EOS_RGB(150, 235, 205)
#define FOOD EOS_RGB(235, 90, 70)

enum { UP, RIGHT, DOWN, LEFT };
typedef struct { int8_t x, y; } cell_t;

static int s_cell;              /* pixels: larger on large displays */

static cell_t s_body[MAX_COLUMNS * MAX_ROWS];     /* a ring: s_tail is the oldest cell */
static bool s_used[MAX_ROWS][MAX_COLUMNS];
static int s_tail, s_length, s_grow, s_columns, s_rows, s_left, s_score;
static cell_t s_food;

static void draw_cell(cell_t cell, eos_color_t color)
{
    eos_gfx_fill(s_left + cell.x * CELL, TOP + cell.y * CELL, CELL - 1, CELL - 1, color);
}

static void draw_score(void)
{
    char text[32];
    snprintf(text, sizeof(text), "Score %d  ", s_score);
    eos_gfx_text(s_left, 3, text, EOS_FONT_TEXT, EOS_WHITE, BACKGROUND);
}

static void push(cell_t cell)
{
    s_body[(s_tail + s_length++) % (MAX_COLUMNS * MAX_ROWS)] = cell;
    s_used[cell.y][cell.x] = true;
}

static cell_t head(void) { return s_body[(s_tail + s_length - 1) % (MAX_COLUMNS * MAX_ROWS)]; }

static void place_food(void)
{
    do {
        s_food.x = esp_random() % s_columns;
        s_food.y = esp_random() % s_rows;
    } while (s_used[s_food.y][s_food.x]);
    eos_gfx_disc(s_left + s_food.x * CELL + CELL / 2 - 1, TOP + s_food.y * CELL + CELL / 2 - 1, CELL / 2 - 2, FOOD);
}

static void message(const char *title, const char *hint)
{
    const int width = eos_gfx_width() < 224 ? eos_gfx_width() - 4 : 220, height = 80;
    const int x = (eos_gfx_width() - width) / 2, y = (eos_gfx_height() - height) / 2;
    eos_gfx_fill(x, y, width, height, BACKGROUND);
    eos_gfx_rect(x, y, width, height, SNAKE);
    eos_gfx_text(x + (width - eos_gfx_text_width(title, EOS_FONT_BIG)) / 2, y + 10, title, EOS_FONT_BIG, EOS_WHITE, BACKGROUND);
    eos_gfx_text(x + (width - eos_gfx_text_width(hint, EOS_FONT_TEXT)) / 2, y + 52, hint, EOS_FONT_TEXT, WALL | EOS_RGB(128, 128, 128), BACKGROUND);
}

static void draw_board(void)
{
    eos_gfx_fill(0, 0, eos_gfx_width(), eos_gfx_height(), BACKGROUND);
    eos_gfx_rect(s_left - 2, TOP - 2, s_columns * CELL + 3, s_rows * CELL + 3, WALL);
    draw_score();
    for (int i = 0; i < s_length; i++) draw_cell(s_body[(s_tail + i) % (MAX_COLUMNS * MAX_ROWS)], SNAKE);
}

static void new_game(void)
{
    memset(s_used, 0, sizeof(s_used));
    s_tail = s_length = s_score = 0;
    s_grow = 3;
    push((cell_t){ s_columns / 4, s_rows / 2 });
    draw_board();
    place_food();
}

/* @return false when the snake hits something */
static bool step(int direction)
{
    static const cell_t moves[] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
    cell_t next = head();
    draw_cell(next, SNAKE);
    next.x += moves[direction].x;
    next.y += moves[direction].y;
    if (s_grow > 0) {
        s_grow--;
    } else {
        const cell_t tail = s_body[s_tail];
        s_tail = (s_tail + 1) % (MAX_COLUMNS * MAX_ROWS);
        s_length--;
        s_used[tail.y][tail.x] = false;
        draw_cell(tail, BACKGROUND);
    }
    if (next.x < 0 || next.y < 0 || next.x >= s_columns || next.y >= s_rows || s_used[next.y][next.x]) return false;
    push(next);
    draw_cell(next, HEAD);
    if (next.x == s_food.x && next.y == s_food.y) {
        s_score++;
        s_grow += 2;
        draw_score();
        if (s_length + s_grow < s_columns * s_rows) place_food();
    }
    return true;
}

static bool is_quit(eos_key_t key) { return key == EOS_KEY_BACK || key == EOS_KEY_ESC || key == EOS_KEY_START; }

/* Waits for OK. @return false to quit */
static bool wait_ok(void)
{
    eos_key_t key;
    while (true) {
        if (!eos_key_read(&key, 1000)) continue;
        if (is_quit(key)) return false;
        if (key == EOS_KEY_OK || key == EOS_KEY_ENTER || key == ' ') return true;
    }
}

/* @return false when the player quits */
static bool play(void)
{
    int direction = RIGHT, wanted = RIGHT;
    new_game();
    while (true) {
        int period = FIRST_STEP_MS - s_score * 6;
        if (period < LAST_STEP_MS) period = LAST_STEP_MS;
        const int64_t end = esp_timer_get_time() + period * 1000;
        int64_t left;
        while ((left = end - esp_timer_get_time()) > 0) {
            eos_key_t key;
            if (!eos_key_read(&key, left / 1000 + 1)) break;
            if (is_quit(key)) return false;
            switch (key) {
                case EOS_KEY_UP: wanted = UP; break;
                case EOS_KEY_DOWN: wanted = DOWN; break;
                case EOS_KEY_LEFT: wanted = LEFT; break;
                case EOS_KEY_RIGHT: wanted = RIGHT; break;
                case EOS_KEY_PREV: wanted = (direction + 3) % 4; break;
                case EOS_KEY_NEXT: wanted = (direction + 1) % 4; break;
                case EOS_KEY_OK: case EOS_KEY_ENTER: case ' ':
                    message("Pause", "OK : continuer");
                    if (!wait_ok()) return false;
                    draw_board();
                    eos_gfx_disc(s_left + s_food.x * CELL + CELL / 2 - 1, TOP + s_food.y * CELL + CELL / 2 - 1, CELL / 2 - 2, FOOD);
                    break;
                default: break;
            }
            if ((wanted + 2) % 4 == direction) wanted = direction;      /* no U-turn */
        }
        direction = wanted;
        if (!step(direction)) return true;
    }
}

static int snake_main(int argc, char **argv)
{
    if (eos_gfx_begin() != ESP_OK) {
        printf("This app needs a display.\n");
        return 1;
    }
    const int shorter = eos_gfx_width() < eos_gfx_height() ? eos_gfx_width() : eos_gfx_height();
    s_cell = shorter < 300 ? 12 : shorter / 25;
    s_columns = (eos_gfx_width() - 8) / CELL;
    s_rows = (eos_gfx_height() - TOP - 4) / CELL;
    if (s_columns > MAX_COLUMNS) s_columns = MAX_COLUMNS;
    if (s_rows > MAX_ROWS) s_rows = MAX_ROWS;
    s_left = (eos_gfx_width() - s_columns * CELL) / 2;
    int best = 0;
    while (play()) {
        if (s_score > best) best = s_score;
        message("Perdu !", "OK : rejouer");
        if (!wait_ok()) break;
    }
    if (s_score > best) best = s_score;
    eos_gfx_end();
    printf("Best score: %d\n", best);
    return 0;
}

EOS_APP(snake_main)
