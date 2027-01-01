/*
 * The minesweeper. Its rules are in eos_mines.c. The grid fills the display, with squares large enough for a finger.
 * Finger: a touch digs, a long one puts a flag. Buttons: left and right move, OK digs, and OK held down puts a flag.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_mines.h"
#include "esp_random.h"

#include <stdio.h>
#include <string.h>

enum { BUTTON_FLAG, BUTTON_LEVEL, BUTTON_NEW, BUTTONS };

static eos_mines_t s_game;              /* stays when the screen is left */
static int s_level, s_seconds;
static bool s_flag_mode;                /* a touch puts a flag */
static int s_cursor;                    /* a square or, from -BUTTONS to -1, a button */
static bool s_by_keys;                  /* the cursor is shown */
static int s_pressed;                   /* the square where the finger came down */
static int s_cell, s_left, s_top;       /* pixels, in s_grid */
static lv_obj_t *s_grid, *s_state, *s_buttons[BUTTONS];         /* only used while the screen is shown */

/* ---- Drawing ---- */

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

static void draw_mine(lv_layer_t *layer, const lv_area_t *area, lv_color_t color)
{
    const int x = (area->x1 + area->x2) / 2, y = (area->y1 + area->y2) / 2, size = lv_area_get_width(area);
    const int radius = size / 4, thin = LV_MAX(size / 24, 1), length = size * 3 / 8;
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    shape.bg_color = color;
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
    static const uint32_t colors[] = { 0x4C8DF5, 0x3A9A62, 0xE0574A, 0x9A6CD9, 0xC98A2C, 0x2C9FAE, 0xD0588A, 0x808080 };
    const uint8_t square = s_game.squares[index];
    const bool over = s_game.state == EOS_MINES_LOST, open = square & EOS_MINES_OPEN;
    const lv_color_t red = lv_color_hex(0xD8483C);
    lv_draw_rect_dsc_t back;
    lv_draw_rect_dsc_init(&back);
    back.radius = s_cell / 8;
    back.bg_color = square & EOS_MINES_HIT ? red : open ? EOS_COLOR_SURFACE : EOS_COLOR_ICON;
    back.bg_opa = open && !(square & EOS_MINES_HIT) ? LV_OPA_50 : LV_OPA_COVER;
    if (s_by_keys && index == s_cursor) {
        back.border_color = EOS_COLOR_ACCENT;
        back.border_width = LV_MAX(s_cell / 10, 2);
    }
    lv_draw_rect(layer, &back, area);
    /* At the end, the mines appear, and the flags that were wrong turn red */
    if (square & EOS_MINES_FLAG) {
        draw_flag(layer, area, over && !(square & EOS_MINES_MINE) ? red : lv_color_white());
    } else if ((square & EOS_MINES_MINE) && (open || over)) {
        draw_mine(layer, area, lv_color_white());
    } else if (open && (square & EOS_MINES_AROUND)) {
        const int number = square & EOS_MINES_AROUND;
        const char text[] = { '0' + number, '\0' };
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.font = s_cell >= 36 ? &eos_font_big : eos_ui_layout()->text;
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

static void draw_flag_button(lv_event_t *event)
{
    lv_area_t area;
    lv_obj_get_coords(s_buttons[BUTTON_FLAG], &area);
    const int size = lv_area_get_height(&area), x = (area.x1 + area.x2 - size) / 2;
    const lv_area_t square = { x, area.y1, x + size, area.y2 };
    draw_flag(lv_event_get_layer(event), &square, s_flag_mode ? EOS_COLOR_ON_ACCENT : EOS_COLOR_TEXT);
}

/* ---- Game ---- */

static void refresh_state(void)
{
    char text[48];
    const bool narrow = eos_ui_width() < 300;
    if (s_game.state == EOS_MINES_WON || s_game.state == EOS_MINES_LOST) {
        const char *result = s_game.state == EOS_MINES_WON ? TXT_MINES_WON : TXT_MINES_LOST;
        if (narrow) strlcpy(text, result, sizeof(text));
        else snprintf(text, sizeof(text), "%s  %d:%02d", result, s_seconds / 60, s_seconds % 60);
    } else {
        snprintf(text, sizeof(text), narrow ? "%d  %d:%02d" : "%d    %d:%02d", s_game.mines - s_game.flags, s_seconds / 60, s_seconds % 60);
    }
    if (strcmp(lv_label_get_text(s_state), text) != 0) lv_label_set_text(s_state, text);
}

static void refresh_all(void)
{
    static const char *const levels[] = TXT_MINES_LEVELS;
    refresh_state();
    lv_label_set_text(lv_obj_get_child(s_buttons[BUTTON_LEVEL], 0), eos_ui_layout()->level == EOS_UI_SMALL ? (const char *[]){ "1", "2", "3" }[s_level] : levels[s_level]);
    lv_obj_set_style_bg_color(s_buttons[BUTTON_FLAG], s_flag_mode ? EOS_COLOR_ACCENT : EOS_COLOR_SURFACE, 0);
    for (int i = 0; i < BUTTONS; i++) lv_obj_set_style_border_width(s_buttons[i], s_by_keys && s_cursor == i - BUTTONS ? 2 : 0, 0);
    lv_obj_invalidate(s_grid);
}

static void every_second(void)
{
    if (s_game.state != EOS_MINES_PLAYING) return;
    s_seconds++;
    refresh_state();
}

static void start_game(int columns, int rows)
{
    static const int percent[] = { 12, 16, 20 };
    eos_mines_start(&s_game, columns, rows, columns * rows * percent[s_level] / 100);
    s_seconds = 0;
    s_flag_mode = false;
    if (s_cursor >= columns * rows) s_cursor = 0;
}

static void play(int index, bool flag)
{
    const int column = index % s_game.columns, row = index / s_game.columns;
    if (flag) eos_mines_flag(&s_game, column, row);
    else eos_mines_dig(&s_game, column, row, esp_random);
    if (s_by_keys && s_game.state > EOS_MINES_PLAYING) s_cursor = BUTTON_NEW - BUTTONS;       /* OK plays again */
    refresh_all();
}

static void press_button(int button)
{
    if (button == BUTTON_FLAG) {
        s_flag_mode = !s_flag_mode;
    } else {
        if (button == BUTTON_LEVEL) s_level = (s_level + 1) % 3;
        start_game(s_game.columns, s_game.rows);
        if (button == BUTTON_NEW) s_cursor = 0;
    }
    refresh_all();
}

static void button_clicked(lv_event_t *event)
{
    s_by_keys = false;
    press_button((intptr_t)lv_event_get_user_data(event));
}

/* ---- Finger ---- */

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
    if (code != LV_EVENT_SHORT_CLICKED && code != LV_EVENT_LONG_PRESSED) return;
    if (index < 0 || index != s_pressed) return;
    s_by_keys = false;
    s_cursor = index;
    play(index, code == LV_EVENT_LONG_PRESSED || (s_flag_mode && !(s_game.squares[index] & EOS_MINES_OPEN)));
}

/* ---- Keys ---- */

static bool move(int step)
{
    const int count = s_game.columns * s_game.rows;
    if (!s_by_keys) {
        s_by_keys = true;       /* the first key only shows the cursor */
    } else if (step == 1 || step == -1) {
        s_cursor = (s_cursor + BUTTONS + step + count + BUTTONS) % (count + BUTTONS) - BUTTONS;
    } else if (s_cursor < 0) {
        if (step > 0) s_cursor = 0;
    } else if (s_cursor + step < 0) {
        s_cursor = BUTTON_FLAG - BUTTONS;
    } else if (s_cursor + step < count) {
        s_cursor += step;
    }
    refresh_all();
    return true;
}

static bool on_key(eos_key_t key)
{
    /* Without a touch screen, the middle button held down is the only way to put a flag with the front buttons */
    const bool closed = s_cursor >= 0 && !(s_game.squares[s_cursor] & EOS_MINES_OPEN) && s_game.state <= EOS_MINES_PLAYING;
    switch (key) {
        case EOS_KEY_PREV: case EOS_KEY_LEFT: return move(-1);
        case EOS_KEY_NEXT: case EOS_KEY_RIGHT: return move(1);
        case EOS_KEY_UP: return move(-s_game.columns);
        case EOS_KEY_DOWN: return move(s_game.columns);
        case EOS_KEY_OK: case EOS_KEY_ENTER: case ' ':
            if (!s_by_keys) return move(0);
            if (s_cursor < 0) press_button(s_cursor + BUTTONS);
            else play(s_cursor, s_flag_mode && closed);
            return true;
        case EOS_KEY_BACK:
            if (eos_ui_touch() || !closed) return false;
            play(s_cursor, true);
            return true;
        case 'f': case 'F':
            if (s_by_keys && closed) play(s_cursor, true);
            return true;
        case 'n': case 'N': press_button(BUTTON_NEW); return true;
        default: return eos_key_is_char(key);
    }
}

/* ---- Screen ---- */

static lv_obj_t *add_button(lv_obj_t *bar, int button, int width, int right, const char *text)
{
    lv_obj_t *object = lv_button_create(bar);
    lv_group_remove_obj(object);
    lv_obj_remove_style_all(object);
    lv_obj_set_size(object, width, eos_ui_layout()->title_height - 2);
    lv_obj_align(object, LV_ALIGN_RIGHT_MID, -right, 0);
    lv_obj_set_style_radius(object, eos_ui_px(8), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(object, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_border_color(object, EOS_COLOR_TEXT, 0);
    lv_obj_t *label = lv_label_create(object);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    lv_obj_add_event_cb(object, button_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)button);
    s_buttons[button] = object;
    return object;
}

static void build(lv_obj_t *content)
{
    static const int cells[] = { 18, 24, 32, 46 };
    const eos_ui_layout_t *layout = eos_ui_layout();
    const bool small = layout->level == EOS_UI_SMALL;
    const int width = eos_ui_width(), height = lv_obj_get_style_height(content, 0) - layout->title_height;
    s_by_keys = !eos_ui_touching();

    lv_obj_t *bar = lv_obj_create(content);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, lv_pct(100), layout->title_height);
    s_state = lv_label_create(bar);
    lv_label_set_text(s_state, "");
    lv_obj_align(s_state, LV_ALIGN_LEFT_MID, eos_ui_px(small ? 4 : 10), 0);
    const int gap = eos_ui_px(small ? 2 : 6), narrow = eos_ui_px(small ? 24 : 40), wide = eos_ui_px(small ? 24 : 70);
    add_button(bar, BUTTON_NEW, narrow, gap, LV_SYMBOL_REFRESH);
    add_button(bar, BUTTON_LEVEL, wide, 2 * gap + narrow, "");
    lv_obj_add_event_cb(add_button(bar, BUTTON_FLAG, narrow, 3 * gap + narrow + wide, ""), draw_flag_button, LV_EVENT_DRAW_MAIN_END, NULL);

    s_grid = lv_obj_create(content);
    lv_obj_remove_style_all(s_grid);
    lv_obj_set_size(s_grid, width, height);
    lv_obj_set_y(s_grid, layout->title_height);
    lv_obj_set_scrollable(s_grid, false);
    lv_obj_add_event_cb(s_grid, draw_grid, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_grid, grid_touched, LV_EVENT_ALL, NULL);

    /* As many squares as fit, then as large as they can be */
    s_cell = cells[layout->level];
    const int columns = width / s_cell, rows = height / s_cell;
    s_cell = LV_MIN(width / columns, height / rows);
    s_left = (width - columns * s_cell) / 2;
    s_top = (height - rows * s_cell) / 2;
    if (columns != s_game.columns || rows != s_game.rows) start_game(columns, rows);
    if (!eos_ui_touch()) eos_ui_navigation(false);      /* holding left or right moves along the squares */
    refresh_all();
}

static void leave(void)
{
    if (!eos_ui_touch()) eos_ui_navigation(true);
}

void eos_ui_mines(void)
{
    static const eos_screen_t screen = { .build = build, .refresh = every_second, .key = on_key, .back = eos_ui_home, .leave = leave };
    eos_ui_show(&screen);
}
