/* The frame of the graphical interface: status bar, title, content, navigation bar, and where the keys go. */
#include "eos_ui.h"
#if CONFIG_EOS_UI_HUGE
#include "eos_lv.h"
#endif
#include "eos_ui_priv.h"
#include "eos.h"
#include "eos_board.h"
#include "eos_bt.h"
#include "eos_display.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_console.h"

#define SCROLL_STEP eos_ui_px(40)

static const eos_screen_t *s_screen;
static lv_obj_t *s_clock, *s_sd, *s_wifi, *s_access_point, *s_bluetooth, *s_battery, *s_battery_text, *s_title, *s_content;
static int s_wifi_bars;             /* 0 to 4 */
static lv_obj_t *s_menu;            /* the list of the settings, next to s_content, or NULL */
static lv_obj_t *s_icons[3];        /* back, home and recent apps */
static lv_obj_t *s_hints[3];
static lv_group_t *s_group;
static uint32_t s_pending_key;      /* LVGL key to report as released */
static lv_indev_t *s_touch, *s_mouse;
static lv_obj_t *s_cursor;

bool eos_ui_touch(void) { return eos_board()->touch; }

static uint32_t route_key(eos_key_t key);

/* ---- Layout ---- */

int eos_ui_width(void) { return lv_display_get_horizontal_resolution(NULL); }
int eos_ui_height(void) { return lv_display_get_vertical_resolution(NULL); }

#define FONTS .text = &eos_font_text, .title = &eos_font_text, .big = &eos_font_big, .clock = &eos_font_big, .mono = &eos_font_mono, .icons = &eos_font_icons
#if CONFIG_EOS_UI_HUGE
#define IS_ENABLED_HUGE true
#define HUGE_FONTS .text = &eos_font_text_huge, .title = &eos_font_big, .big = &eos_font_big_huge, .clock = &eos_font_clock_huge, \
                   .mono = &eos_font_mono_huge, .icons = &eos_font_icons_huge
#else
#define IS_ENABLED_HUGE false
#define HUGE_FONTS FONTS
#endif

const eos_ui_layout_t *eos_ui_layout(void)
{
    static const eos_ui_layout_t layouts[] = {
        { EOS_UI_SMALL, 16, 18, 18, 84, 32, 72, FONTS },
        { EOS_UI_STANDARD, 20, 26, 24, 120, 40, 74, FONTS },
        { EOS_UI_LARGE, 26, 34, 32, 150, 52, 88, FONTS },
        { EOS_UI_HUGE, 40, 56, 52, 270, 96, 146, HUGE_FONTS },
        { EOS_UI_HUGE, 36, 52, 48, 216, 76, 128, HUGE_FONTS },      /* 800x480: two rows of icons, and some room above the keyboard */
    };
    const int shorter = LV_MIN(eos_ui_width(), eos_ui_height()), longer = LV_MAX(eos_ui_width(), eos_ui_height());
    if (IS_ENABLED_HUGE && shorter >= 480 && longer >= 800) return &layouts[shorter < 600 ? 4 : 3];
    return &layouts[shorter < 200 ? EOS_UI_SMALL : shorter >= 320 && longer >= 480 ? EOS_UI_LARGE : EOS_UI_STANDARD];
}

int eos_ui_px(int length) { return eos_ui_layout()->level == EOS_UI_HUGE ? length * 8 / 5 : length; }

#define MENU_WIDTH (eos_ui_width() * 7 / 20)

static int s_content_width;

int eos_ui_content_width(void) { return s_content_width ? s_content_width : eos_ui_width(); }
bool eos_ui_two_panes(void) { return eos_ui_layout()->level == EOS_UI_HUGE && eos_ui_width() >= 800; }

/* ---- Frame ---- */

static lv_obj_t *create_box(lv_obj_t *parent, int width, int height)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, width, height);
    return box;
}

static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

/* The usual fan: a dot and three arcs, lit from the bottom up as the signal gets better */
static void draw_wifi(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(s_wifi, &area);
    const int x = (area.x1 + area.x2) / 2, y = area.y2 - 1;
    for (int bar = 1; bar <= 4; bar++) {
        const lv_color_t color = lv_obj_get_style_text_color(s_wifi, 0);
        const lv_opa_t opa = bar <= s_wifi_bars ? LV_OPA_COVER : LV_OPA_30;
        if (bar == 1) {
            lv_draw_rect_dsc_t dot;
            lv_draw_rect_dsc_init(&dot);
            dot.radius = LV_RADIUS_CIRCLE;
            dot.bg_color = color;
            dot.bg_opa = opa;
            const int half = eos_ui_px(1);
            const lv_area_t box = { x - half, y - half, x + half, y + half };
            lv_draw_rect(layer, &dot, &box);
            continue;
        }
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = color;
        arc.opa = opa;
        arc.width = eos_ui_px(2);
        arc.center = (lv_point_t){ x, y };
        arc.radius = eos_ui_px(bar * 4 - 3);
        arc.start_angle = 225;
        arc.end_angle = 315;
        lv_draw_arc(layer, &arc);
    }
}

static void refresh_battery(void)
{
    static const char *const levels[] = {
        LV_SYMBOL_BATTERY_EMPTY, LV_SYMBOL_BATTERY_1, LV_SYMBOL_BATTERY_2, LV_SYMBOL_BATTERY_3, LV_SYMBOL_BATTERY_FULL,
    };
    eos_battery_t battery;
    const bool present = eos_battery(&battery);
    lv_obj_set_hidden(s_battery, !present);
    lv_obj_set_hidden(s_battery_text, !present || battery.percent < 0 || eos_ui_layout()->level == EOS_UI_SMALL);
    if (!present) return;
    char text[16];
    set_text(s_battery, battery.percent < 0 ? LV_SYMBOL_USB : battery.charging ? LV_SYMBOL_CHARGE : levels[(battery.percent + 12) / 25]);
    snprintf(text, sizeof(text), "%d %%", battery.percent);
    set_text(s_battery_text, text);
    const bool low = battery.percent >= 0 && battery.percent < 15 && !battery.charging;
    lv_obj_set_style_text_color(s_battery, low ? lv_palette_main(LV_PALETTE_RED) : EOS_COLOR_TEXT, 0);
}

static void refresh_status(void)
{
    char text[32];
    set_text(s_clock, eos_ui_time(text, sizeof(text), "%H:%M") ? text : "EspOS");

    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    bool sd = false;
    for (size_t i = 0; i < count; i++) sd |= mounts[i].mounted && strcmp(mounts[i].path, "/sd") == 0;
    set_text(s_sd, sd ? LV_SYMBOL_SD_CARD : "");

    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    /* All grey until connected. The board's own network has another icon. */
    const bool connected = wifi.state == EOS_WIFI_CONNECTED;
    const int bars = !connected ? 0 : wifi.rssi >= -55 ? 4 : wifi.rssi >= -67 ? 3 : wifi.rssi >= -78 ? 2 : 1;
    lv_obj_set_hidden(s_wifi, !connected && wifi.state != EOS_WIFI_CONNECTING);
    if (bars != s_wifi_bars) lv_obj_invalidate(s_wifi);
    s_wifi_bars = bars;
    lv_obj_set_hidden(s_access_point, !wifi.ap_active);
    /* Grey until a device is connected */
    eos_bt_status_t bt;
    eos_bt_status(&bt);
    lv_obj_set_hidden(s_bluetooth, !bt.running);
    lv_obj_set_style_text_color(s_bluetooth, bt.connected ? EOS_COLOR_TEXT : EOS_COLOR_MUTED, 0);
    refresh_battery();
}

static void start_mouse(void);

static void every_second(lv_timer_t *timer)
{
    /* Bluetooth starts after the interface, as it can take seconds */
    if (!s_mouse) {
        eos_bt_status_t bt;
        eos_bt_status(&bt);
        if (bt.running) start_mouse();
    }
    refresh_status();
    if (s_menu) eos_ui_settings_list_refresh();
    if (s_screen->refresh) s_screen->refresh();
}

/* Not through the queue: this way LVGL knows that it comes from a finger, and highlights nothing */
static void press_key(lv_event_t *event) { route_key((uintptr_t)lv_event_get_user_data(event)); }

static void build_status_bar(lv_obj_t *root)
{
    lv_obj_t *bar = create_box(root, lv_pct(100), eos_ui_layout()->status_height);
    s_clock = lv_label_create(bar);
    lv_obj_align(s_clock, LV_ALIGN_LEFT_MID, eos_ui_px(10), 0);
    lv_obj_t *right = create_box(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(right, LV_ALIGN_RIGHT_MID, -eos_ui_px(10), 0);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(right, eos_ui_px(8), 0);
    s_sd = lv_label_create(right);
    s_bluetooth = lv_label_create(right);
    s_access_point = lv_label_create(right);
    s_wifi = create_box(right, eos_ui_px(19), eos_ui_px(14));
    lv_obj_add_event_cb(s_wifi, draw_wifi, LV_EVENT_DRAW_MAIN, NULL);
    s_battery = lv_label_create(right);
    s_battery_text = lv_label_create(right);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_label_set_text(s_clock, "");
    lv_label_set_text(s_sd, "");
    lv_label_set_text(s_bluetooth, LV_SYMBOL_BLUETOOTH);
    lv_label_set_text(s_access_point, LV_SYMBOL_UPLOAD);
    lv_label_set_text(s_battery, "");
    lv_label_set_text(s_battery_text, "");
    /* Touching the bar opens the quick settings */
    lv_obj_set_clickable(right, false);
    lv_obj_set_clickable(s_wifi, false);
    lv_obj_add_event_cb(bar, press_key, LV_EVENT_CLICKED, (void *)EOS_KEY_SELECT);
}

/*
 * Above the three front buttons. Android's symbols say what holding a button down does, and the grey text what
 * a short press does. On a touch screen, the symbols are the buttons.
 */
static void build_navigation_bar(lv_obj_t *root)
{
    static const char *const hints[] = { LV_SYMBOL_LEFT, "OK", LV_SYMBOL_RIGHT };
    static const eos_key_t keys[] = { EOS_KEY_BACK, EOS_KEY_START, EOS_KEY_SELECT };
    static lv_point_precise_t triangle[] = { { 10, 1 }, { 1, 6 }, { 10, 11 }, { 10, 1 } };
    for (int i = 0; i < 4; i++) triangle[i] = (lv_point_precise_t){ eos_ui_px(triangle[i].x), eos_ui_px(triangle[i].y) };
    lv_obj_t *bar = create_box(root, lv_pct(100), eos_ui_layout()->navigation_height);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, 0);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *cell = create_box(bar, lv_pct(28), lv_pct(100));
        lv_obj_align(cell, LV_ALIGN_CENTER, (i - 1) * eos_ui_width() * 3 / 10, 0);
        lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(cell, eos_ui_layout()->level == EOS_UI_SMALL ? 5 : 12, 0);
        if (i == 0) {
            s_icons[i] = lv_line_create(cell);
            lv_line_set_points(s_icons[i], triangle, 4);
            lv_obj_set_style_line_width(s_icons[i], eos_ui_px(2), 0);
            lv_obj_set_style_line_rounded(s_icons[i], true, 0);
        } else {
            s_icons[i] = create_box(cell, eos_ui_px(12), eos_ui_px(12));
            lv_obj_set_style_border_width(s_icons[i], eos_ui_px(2), 0);
            lv_obj_set_style_radius(s_icons[i], i == 1 ? LV_RADIUS_CIRCLE : 2, 0);
        }
        s_hints[i] = lv_label_create(cell);
        lv_label_set_text(s_hints[i], hints[i]);
        lv_obj_set_hidden(s_hints[i], eos_ui_touch());
        lv_obj_set_clickable(s_icons[i], false);
        lv_obj_set_style_radius(cell, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(cell, LV_OPA_20, LV_STATE_PRESSED);
        lv_obj_add_event_cb(cell, press_key, LV_EVENT_CLICKED, (void *)(uintptr_t)keys[i]);
    }
}

void eos_ui_color_frame(void)
{
    lv_obj_t *root = lv_screen_active();
    lv_obj_set_style_bg_grad_color(root, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_text_color(root, EOS_COLOR_TEXT, 0);
    for (int i = 0; i < 3; i++) {
        lv_obj_set_style_line_color(s_icons[i], EOS_COLOR_TEXT, 0);
        lv_obj_set_style_border_color(s_icons[i], EOS_COLOR_TEXT, 0);
        lv_obj_set_style_text_color(s_hints[i], EOS_COLOR_MUTED, 0);
        lv_obj_set_style_bg_color(lv_obj_get_parent(s_icons[i]), EOS_COLOR_TEXT, 0);
    }
}

static void build_frame(void)
{
    lv_obj_t *root = lv_screen_active();
    lv_obj_set_scrollable(root, false);
    build_status_bar(root);
    build_navigation_bar(root);
    s_title = lv_label_create(root);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_font(s_title, eos_ui_layout()->title, 0);
    eos_ui_color_frame();
}

void eos_ui_navigation(bool shown)
{
    eos_buttons_navigate(shown);
    if (eos_ui_touch()) return;
    for (int i = 0; i < 3; i++) lv_obj_set_hidden(s_icons[i], !shown);
}

const eos_screen_t *eos_ui_current(void) { return s_screen; }

static void set_shift(void *object, int32_t shift) { lv_obj_set_style_translate_y(object, shift, 0); }

/* The new content comes up a little. Not faded: that would take a buffer of the size of the content. */
static void slide_in(void)
{
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, s_content);
    lv_anim_set_exec_cb(&animation, set_shift);
    lv_anim_set_values(&animation, eos_ui_px(20), 0);
    lv_anim_set_duration(&animation, 160);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
    lv_anim_start(&animation);
}

void eos_ui_show(const eos_screen_t *screen)
{
    eos_ui_text_field_leave();
    if (s_screen && s_screen->leave) s_screen->leave();
    const bool changed = s_screen != screen;
    s_screen = screen;
    lv_obj_t *root = lv_screen_active();
    const eos_ui_layout_t *layout = eos_ui_layout();
    const int top = layout->status_height + (screen->title ? layout->title_height : 0);
    const bool two_panes = screen->pane && eos_ui_two_panes();
    const int left = two_panes ? MENU_WIDTH : 0, line = lv_font_get_line_height(layout->title);
    lv_obj_set_size(s_title, eos_ui_width() - left - 2 * eos_ui_px(14), line);
    lv_obj_set_pos(s_title, left + eos_ui_px(14), layout->status_height + (layout->title_height - line) / 2);
    lv_label_set_text(s_title, screen->title ? screen->title : "");
    lv_obj_set_style_bg_color(root, screen->wallpaper ? EOS_COLOR_WALLPAPER : EOS_COLOR_BACKGROUND, 0);
    const bool image = eos_ui_wallpaper_apply(root, screen->wallpaper);
    lv_obj_set_style_bg_grad_dir(root, screen->wallpaper && !image ? LV_GRAD_DIR_VER : LV_GRAD_DIR_NONE, 0);
    lv_group_remove_all_objs(s_group);
    if (s_content) {
        /* The caller may be a callback of one of its children */
        lv_obj_set_hidden(s_content, true);
        lv_obj_delete_async(s_content);
    }
    if (s_menu) {
        lv_obj_set_hidden(s_menu, true);
        lv_obj_delete_async(s_menu);
        s_menu = NULL;
    }
    s_content_width = eos_ui_width() - left;
    s_content = create_box(root, s_content_width, eos_ui_height() - top - layout->navigation_height);
    lv_obj_set_pos(s_content, left, top);
    screen->build(s_content);
    if (two_panes) {
        /* After the entry, that gets the focus if it has something to select */
        const int width = s_content_width;
        s_content_width = MENU_WIDTH;
        s_menu = create_box(root, MENU_WIDTH, eos_ui_height() - layout->status_height - layout->navigation_height);
        lv_obj_set_y(s_menu, layout->status_height);
        eos_ui_settings_list(s_menu, screen->pane);
        s_content_width = width;
    }
    /* The arrow keys need the places right away. What got the focus before them scrolled to a wrong place. */
    lv_obj_update_layout(root);
    for (uint32_t i = 0; i < lv_obj_get_child_count(s_content); i++) lv_obj_scroll_to_y(lv_obj_get_child(s_content, i), 0, LV_ANIM_OFF);
    if (lv_group_get_focused(s_group)) lv_obj_scroll_to_view_recursive(lv_group_get_focused(s_group), LV_ANIM_OFF);
    if (changed && layout->level == EOS_UI_HUGE) slide_in();
    refresh_status();
}

/* ---- Keys ---- */

static uint32_t to_lvgl(eos_key_t key)
{
    switch (key) {
        case EOS_KEY_UP: case EOS_KEY_LEFT: case EOS_KEY_PREV: return LV_KEY_PREV;
        case EOS_KEY_DOWN: case EOS_KEY_RIGHT: case EOS_KEY_NEXT: case EOS_KEY_TAB: return LV_KEY_NEXT;
        case EOS_KEY_ENTER: case EOS_KEY_OK: case ' ': return LV_KEY_ENTER;
        default: return 0;
    }
}

/* Arrows: selects the closest object on that side of the selected one. @return false for another key */
static bool move_focus(eos_key_t key)
{
    if (key < EOS_KEY_UP || key > EOS_KEY_RIGHT) return false;
    lv_obj_t *from = lv_group_get_focused(s_group), *best = NULL;
    if (!from) return false;
    lv_area_t a, b;
    lv_obj_get_coords(from, &a);
    int32_t best_distance = INT32_MAX;
    for (uint32_t i = 0; i < lv_group_get_obj_count(s_group); i++) {
        lv_obj_t *object = lv_group_get_obj_by_index(s_group, i);
        lv_obj_get_coords(object, &b);
        const int32_t dx = (b.x1 + b.x2 - a.x1 - a.x2) / 2, dy = (b.y1 + b.y2 - a.y1 - a.y2) / 2;
        const bool vertical = key == EOS_KEY_UP || key == EOS_KEY_DOWN;
        int32_t along = vertical ? dy : dx;
        if (key == EOS_KEY_UP || key == EOS_KEY_LEFT) along = -along;
        const int32_t across = LV_ABS(vertical ? dx : dy);
        /* Left and right stay in the row */
        if (along <= 4 || (!vertical && across > 4)) continue;
        if (along * 3 + across < best_distance) {
            best_distance = along * 3 + across;
            best = object;
        }
    }
    if (best) lv_group_focus_obj(best);
    return true;
}

/* @return the key that LVGL has to handle, or 0 */
static uint32_t route_key(eos_key_t key)
{
    if (eos_ui_text_field_key(key)) return 0;
    if (s_screen->key && s_screen->key(key)) return 0;
    if (key == EOS_KEY_START) {
        eos_ui_home();
        return 0;
    }
    if (key == EOS_KEY_BACK || key == EOS_KEY_ESC || key == EOS_KEY_BACKSPACE) {
        if (s_screen->back) s_screen->back();
        return 0;
    }
    if (key == EOS_KEY_SELECT) {
        eos_ui_recents();
        return 0;
    }
    if (move_focus(key)) return 0;
    const uint32_t lvgl_key = to_lvgl(key);
    if (lvgl_key && lv_group_get_obj_count(s_group) == 0) {
        /* Nothing to select: scroll instead */
        const int32_t step = lvgl_key == LV_KEY_NEXT ? -SCROLL_STEP : lvgl_key == LV_KEY_PREV ? SCROLL_STEP : 0;
        if (step) lv_obj_scroll_by_bounded(s_content, 0, step, LV_ANIM_OFF);
        return 0;
    }
    return lvgl_key;
}

static void read_keys(lv_indev_t *indev, lv_indev_data_t *data)
{
    data->state = LV_INDEV_STATE_RELEASED;
    data->key = s_pending_key;
    if (s_pending_key) {
        s_pending_key = 0;
        data->continue_reading = true;
        return;
    }
    eos_key_t key;
    if (eos_key_grabbed() || !eos_key_read(&key, 0)) return;
    s_pending_key = route_key(key);
    if (s_pending_key) {
        data->key = s_pending_key;
        data->state = LV_INDEV_STATE_PRESSED;
    }
    data->continue_reading = true;
}

static void read_touch(lv_indev_t *indev, lv_indev_data_t *data)
{
    int x, y;
    const bool down = eos_touch_pointer(&x, &y);
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (down) data->point = (lv_point_t){ x, y };       /* LVGL keeps the last one */
}

bool eos_ui_touching(void)
{
    lv_indev_t *active = lv_indev_active();
    return active && (active == s_touch || active == s_mouse);
}

/* ---- Bluetooth mouse ---- */

static void draw_cursor(lv_event_t *event)
{
    lv_area_t area;
    lv_obj_get_coords(s_cursor, &area);
    /* An arrow, in the opposite colour on a slightly larger one */
    for (int border = 1; border >= 0; border--) {
        lv_draw_triangle_dsc_t arrow;
        lv_draw_triangle_dsc_init(&arrow);
        arrow.color = border ? EOS_COLOR_BACKGROUND : EOS_COLOR_TEXT;
        const int in = border ? 0 : 1, size = border ? 15 : 11;
        arrow.p[0] = (lv_point_precise_t){ area.x1 + in, area.y1 + in };
        arrow.p[1] = (lv_point_precise_t){ area.x1 + in, area.y1 + in * 2 + size };
        arrow.p[2] = (lv_point_precise_t){ area.x1 + in + size * 3 / 4, area.y1 + in + size * 3 / 4 };
        lv_draw_triangle(lv_event_get_layer(event), &arrow);
    }
}

/* The wheel scrolls the terminal, or the list of the screen */
static void turn_wheel(int steps)
{
    if (s_screen->key && s_screen->key(steps > 0 ? EOS_KEY_PAGE_UP : EOS_KEY_PAGE_DOWN)) return;
    lv_obj_t *list = lv_obj_get_child(s_content, 0);
    if (list) lv_obj_scroll_by_bounded(list, 0, steps * SCROLL_STEP, LV_ANIM_OFF);
}

static void read_mouse(lv_indev_t *indev, lv_indev_data_t *data)
{
    int x, y;
    bool down;
    const bool active = eos_mouse_read(&x, &y, &down);
    lv_obj_set_hidden(s_cursor, !active);
    data->state = active && down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (active) data->point = (lv_point_t){ x, y };
    const int wheel = eos_mouse_wheel();
    if (wheel) turn_wheel(wheel);
}

static void start_mouse(void)
{
    s_cursor = create_box(lv_layer_sys(), 14, 18);
    lv_obj_set_clickable(s_cursor, false);
    lv_obj_set_hidden(s_cursor, true);
    lv_obj_add_event_cb(s_cursor, draw_cursor, LV_EVENT_DRAW_MAIN, NULL);
    s_mouse = lv_indev_create();
    lv_indev_set_type(s_mouse, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(s_mouse, read_mouse);
    lv_indev_set_cursor(s_mouse, s_cursor);
}

#if CONFIG_EOS_UI_HUGE
/* The keyboard that LVGL apps borrow (eos_lv.h) */
static lv_obj_t *keyboard_for_apps(lv_obj_t *field) { return eos_ui_keyboard(lv_obj_get_screen(field), 0, field, NULL); }
#endif

/* ---- Start ---- */

static int cmd_screen(int argc, char **argv)
{
    if (argc == 1) {
        printf("Brightness %d%%, %s\n", eos_display_brightness(), eos_screen_portrait() ? "portrait" : "landscape");
        if (eos_display_panel()) printf("Panel      %d\n", eos_display_panel());
        if (eos_display_flipped()) printf("Upside down\n");
        return 0;
    }
    if (argc == 2 && (strcmp(argv[1], "portrait") == 0 || strcmp(argv[1], "landscape") == 0)) {
        const esp_err_t err = eos_screen_save_portrait(argv[1][0] == 'p');
        if (err == ESP_OK) printf("Saved. Restart the board to apply it: reboot\n");
        else printf("screen: %s\n", err == ESP_ERR_NOT_SUPPORTED ? "this display stays in landscape" : esp_err_to_name(err));
        return err != ESP_OK;
    }
    if (argc == 2 && strcmp(argv[1], "flip") == 0) {
        if (eos_display_set_flipped(!eos_display_flipped()) == ESP_OK) return 0;
        printf("screen: this display cannot be turned\n");
        return 1;
    }
    if (argc == 3 && strcmp(argv[1], "panel") == 0 && eos_display_panel()) {
        if (eos_display_set_panel(atoi(argv[2])) == ESP_OK) {
            printf("Type 'reboot' to use it.\n");
            return 0;
        }
    }
    char *end;
    const long percent = strtol(argv[1], &end, 10);
    if (argc == 2 && end != argv[1] && !*end && eos_display_set_brightness(percent) == ESP_OK) return 0;
    printf("usage: screen [brightness: 0 to 100 | portrait | landscape]\n"
           "       screen flip          turns the image upside down (MIPI displays)\n");
    if (eos_display_panel()) printf("       screen panel 1|2     which panel the board has, when the image is wrong\n");
    return 2;
}

esp_err_t eos_ui_start(void)
{
    esp_err_t err = eos_display_start();
    if (err != ESP_OK) return err;
    err = eos_term_init();
    if (err != ESP_OK) return err;
    const esp_console_cmd_t command = { .command = "screen", .help = "Show or set the brightness, or turn the image", .hint = "[0-100|portrait|landscape|flip]", .func = cmd_screen };
    esp_console_cmd_register(&command);

    eos_display_lock();
    eos_ui_theme_start();
    eos_ui_edit_start();
    s_group = lv_group_create();
    lv_group_set_default(s_group);
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(indev, read_keys);
    lv_indev_set_group(indev, s_group);
    if (eos_ui_touch()) {
        s_touch = lv_indev_create();
        lv_indev_set_type(s_touch, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(s_touch, read_touch);
    }
    eos_bt_status_t bt;
    eos_bt_status(&bt);
    if (bt.running) start_mouse();
    build_frame();
    eos_ui_navigation(true);
    eos_ui_home();
    lv_timer_create(every_second, 1000, NULL);
#if CONFIG_EOS_AUDIO
    eos_ui_alarm_start();
#endif
#if CONFIG_EOS_UI_HUGE
    eos_lv_set_keyboard(keyboard_for_apps);
#endif
    eos_ui_boot_end();
    eos_display_unlock();
    return eos_ui_calibrate_start();
}
