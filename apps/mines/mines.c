/*
 * The minesweeper, as an app of the store for the large displays: the rules are those of the system (eos_mines.c),
 * the screen is made with LVGL. A touch digs, a long one puts a flag, and so does a touch in the flag mode.
 */
#include <stdio.h>
#include <string.h>
#include "eos_app.h"
#include "eos_input.h"
#include "eos_lv.h"
#include "esp_random.h"

#include "../../components/eos_ui/eos_mines.c"

#define BAR 64
/* In the language of the system */
#define T(english, french) (strcmp(eos_language(), "fr") ? (english) : (french))

static eos_mines_t s_game;
static int s_level, s_seconds, s_pressed;
static int s_cell, s_left, s_top;           /* pixels, in s_grid */
static bool s_flag_mode;
static volatile bool s_quit;
static lv_obj_t *s_grid, *s_state, *s_level_label, *s_flag_button;
static lv_timer_t *s_clock;

static void draw_flag(lv_layer_t *layer, const lv_area_t *area, lv_color_t color)
{
    const int size = lv_area_get_width(area), x = area->x1 + size * 3 / 8, top = area->y1 + size / 5, bottom = area->y2 - size / 5;
    lv_draw_rect_dsc_t pole;
    lv_draw_rect_dsc_init(&pole);
    pole.bg_color = color;
    const lv_area_t line = { x, top, x + LV_MAX(size / 16, 1), bottom };
    lv_draw_rect(layer, &pole, &line);
    lv_draw_triangle_dsc_t cloth;
    lv_draw_triangle_dsc_init(&cloth);
    cloth.color = color;
    cloth.p[0] = (lv_point_precise_t){ x, top };
    cloth.p[1] = (lv_point_precise_t){ x, top + size * 3 / 8 };
    cloth.p[2] = (lv_point_precise_t){ x + size * 3 / 8, top + size * 3 / 16 };
    lv_draw_triangle(layer, &cloth);
}

static void draw_mine(lv_layer_t *layer, const lv_area_t *area)
{
    const int x = (area->x1 + area->x2) / 2, y = (area->y1 + area->y2) / 2, size = lv_area_get_width(area);
    const int radius = size / 4, thin = LV_MAX(size / 24, 1), length = size * 3 / 8;
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    shape.bg_color = lv_color_white();
    const lv_area_t across = { x - length, y - thin / 2, x + length, y - thin / 2 + thin - 1 };
    const lv_area_t down = { x - thin / 2, y - length, x - thin / 2 + thin - 1, y + length };
    lv_draw_rect(layer, &shape, &across);
    lv_draw_rect(layer, &shape, &down);
    shape.radius = LV_RADIUS_CIRCLE;
    const lv_area_t disc = { x - radius, y - radius, x + radius, y + radius };
    lv_draw_rect(layer, &shape, &disc);
}

static void draw_square(lv_layer_t *layer, const lv_area_t *area, int index)
{
    static const uint32_t colors[] = { 0x6FA8FF, 0x58C080, 0xFF7A6C, 0xB98CEC, 0xE8AC48, 0x4CC4D2, 0xEC7AAC, 0xB0B0B0 };
    const uint8_t square = s_game.squares[index];
    const bool over = s_game.state == EOS_MINES_LOST, open = square & EOS_MINES_OPEN;
    const lv_color_t red = lv_color_hex(0xD8483C);
    lv_draw_rect_dsc_t back;
    lv_draw_rect_dsc_init(&back);
    back.radius = s_cell / 8;
    back.bg_color = square & EOS_MINES_HIT ? red : lv_color_hex(open ? 0x1c2a26 : 0x3d5a52);
    lv_draw_rect(layer, &back, area);
    /* At the end, the mines appear, and the flags that were wrong turn red */
    if (square & EOS_MINES_FLAG) {
        draw_flag(layer, area, over && !(square & EOS_MINES_MINE) ? red : lv_color_white());
    } else if ((square & EOS_MINES_MINE) && (open || over)) {
        draw_mine(layer, area);
    } else if (open && (square & EOS_MINES_AROUND)) {
        const int number = square & EOS_MINES_AROUND;
        const char text[] = { '0' + number, '\0' };
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.font = eos_lv_font(EOS_LV_TEXT);
        label.color = lv_color_hex(colors[number - 1]);
        label.align = LV_TEXT_ALIGN_CENTER;
        label.text = text;
        label.text_local = 1;
        const int line = lv_font_get_line_height(label.font);
        lv_area_t place = *area;
        place.y1 = (area->y1 + area->y2 - line) / 2 + 1;
        place.y2 = place.y1 + line;
        lv_draw_label(layer, &label, &place);
    }
}

static void draw_grid(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    const lv_area_t *clip = &layer->_clip_area;
    lv_area_t grid;
    lv_obj_get_coords(s_grid, &grid);
    for (int i = 0; i < s_game.columns * s_game.rows; i++) {
        const int x = grid.x1 + s_left + i % s_game.columns * s_cell, y = grid.y1 + s_top + i / s_game.columns * s_cell;
        const lv_area_t area = { x + 1, y + 1, x + s_cell - 1, y + s_cell - 1 };
        if (area.x1 <= clip->x2 && area.x2 >= clip->x1 && area.y1 <= clip->y2 && area.y2 >= clip->y1) draw_square(layer, &area, i);
    }
}

static void refresh(void)
{
    const char *const levels[] = { T("Easy", "Facile"), T("Medium", "Moyen"), T("Hard", "Difficile") };
    char text[48];
    if (s_game.state == EOS_MINES_WON || s_game.state == EOS_MINES_LOST) {
        snprintf(text, sizeof(text), "%s  %d:%02d", s_game.state == EOS_MINES_WON ? T("Won!", "Gagné") : T("Lost", "Perdu"), s_seconds / 60, s_seconds % 60);
    } else {
        snprintf(text, sizeof(text), "%d    %d:%02d", s_game.mines - s_game.flags, s_seconds / 60, s_seconds % 60);
    }
    lv_label_set_text(s_state, text);
    lv_label_set_text(s_level_label, levels[s_level]);
    lv_obj_set_style_bg_color(s_flag_button, lv_color_hex(s_flag_mode ? 0x2bb08a : 0x25332f), 0);
    lv_obj_invalidate(s_grid);
}

static void tick(lv_timer_t *timer)
{
    if (s_game.state != EOS_MINES_PLAYING) return;
    s_seconds++;
    refresh();
}

static void start_game(int columns, int rows)
{
    static const int percent[] = { 12, 16, 20 };
    eos_mines_start(&s_game, columns, rows, columns * rows * percent[s_level] / 100);
    s_seconds = 0;
    s_flag_mode = false;
}

static void flag_mode(lv_event_t *event) { s_flag_mode = !s_flag_mode; refresh(); }
static void next_level(lv_event_t *event) { s_level = (s_level + 1) % 3; start_game(s_game.columns, s_game.rows); refresh(); }
static void again(lv_event_t *event) { start_game(s_game.columns, s_game.rows); refresh(); }
static void quit(lv_event_t *event) { s_quit = true; }

static int square_at_finger(void)
{
    lv_point_t point;
    lv_area_t grid;
    lv_indev_get_point(lv_indev_active(), &point);
    lv_obj_get_coords(s_grid, &grid);
    const int x = point.x - grid.x1 - s_left, y = point.y - grid.y1 - s_top;
    if (x < 0 || y < 0 || x >= s_game.columns * s_cell || y >= s_game.rows * s_cell) return -1;
    return y / s_cell * s_game.columns + x / s_cell;
}

static void grid_touched(lv_event_t *event)
{
    const lv_event_code_t code = lv_event_get_code(event);
    const int index = square_at_finger();
    if (code == LV_EVENT_PRESSED) {
        s_pressed = index;
        return;
    }
    if ((code != LV_EVENT_SHORT_CLICKED && code != LV_EVENT_LONG_PRESSED) || index < 0 || index != s_pressed) return;
    const int column = index % s_game.columns, row = index / s_game.columns;
    if (code == LV_EVENT_LONG_PRESSED || (s_flag_mode && !(s_game.squares[index] & EOS_MINES_OPEN))) eos_mines_flag(&s_game, column, row);
    else eos_mines_dig(&s_game, column, row, esp_random);
    refresh();
}

static lv_obj_t *add_button(lv_obj_t *screen, const char *text, int width, int right, lv_event_cb_t clicked)
{
    lv_obj_t *button = lv_button_create(screen);
    lv_obj_set_size(button, width, BAR - 12);
    lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -right, 6);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x25332f), 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

static void build(lv_obj_t *screen)
{
    const int width = lv_obj_get_width(screen), height = lv_obj_get_height(screen) - BAR;
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x121c19), 0);
    lv_obj_set_style_text_font(screen, eos_lv_font(EOS_LV_TEXT), 0);
    lv_obj_set_style_text_color(screen, lv_color_white(), 0);
    lv_obj_set_scrollable(screen, false);

    s_state = lv_label_create(screen);
    lv_obj_align(s_state, LV_ALIGN_TOP_LEFT, 16, 16);
    add_button(screen, T("Quit", "Quitter"), 100, 8, quit);
    add_button(screen, T("New", "Refaire"), 100, 116, again);
    s_level_label = lv_obj_get_child(add_button(screen, "", 140, 224, next_level), 0);
    s_flag_button = add_button(screen, T("Flag", "Drapeau"), 100, 372, flag_mode);

    s_grid = lv_obj_create(screen);
    lv_obj_remove_style_all(s_grid);
    lv_obj_set_size(s_grid, width, height);
    lv_obj_set_pos(s_grid, 0, BAR);
    lv_obj_set_scrollable(s_grid, false);
    lv_obj_set_clickable(s_grid, true);
    lv_obj_add_event_cb(s_grid, draw_grid, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_grid, grid_touched, LV_EVENT_ALL, NULL);

    s_cell = 52;                    /* large enough for a finger, then as large as they fit */
    const int columns = width / s_cell, rows = height / s_cell;
    s_cell = LV_MIN(width / columns, height / rows);
    s_left = (width - columns * s_cell) / 2;
    s_top = (height - rows * s_cell) / 2;
    start_game(columns, rows);
    refresh();
}

static int mines_main(int argc, char **argv)
{
    lv_obj_t *screen = eos_lv_begin();
    if (!screen) {
        printf("mines: this board cannot lend LVGL to apps\n");
        return 1;
    }
    s_quit = false;
    eos_display_lock();
    lv_obj_update_layout(screen);
    build(screen);
    s_clock = lv_timer_create(tick, 1000, NULL);
    eos_display_unlock();
    while (!s_quit) {
        eos_key_t key;
        if (eos_key_read(&key, 100) && key == EOS_KEY_BACK) break;
    }
    eos_display_lock();
    lv_timer_delete(s_clock);           /* it would call a function that is gone */
    eos_display_unlock();
    eos_lv_end();
    return 0;
}

EOS_APP(mines_main)
