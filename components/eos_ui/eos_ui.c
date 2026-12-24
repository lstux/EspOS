/* The frame of the graphical interface: status bar, title, content, navigation bar, and where the keys go. */
#include "eos_ui.h"
#include "eos_ui_priv.h"
#include "eos.h"
#include "eos_display.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_console.h"

#define SCROLL_STEP 40

static const eos_screen_t *s_screen;
static lv_obj_t *s_clock, *s_sd, *s_wifi, *s_title, *s_content;
static lv_obj_t *s_icons[3];        /* back, home and recent apps */
static lv_group_t *s_group;
static uint32_t s_pending_key;      /* LVGL key to report as released */

/* ---- Layout ---- */

int eos_ui_width(void) { return lv_display_get_horizontal_resolution(NULL); }
int eos_ui_height(void) { return lv_display_get_vertical_resolution(NULL); }

const eos_ui_layout_t *eos_ui_layout(void)
{
    static const eos_ui_layout_t layouts[] = {
        { EOS_UI_SMALL, 16, 18, 18, 84, 32, 72 },
        { EOS_UI_STANDARD, 20, 26, 24, 120, 40, 76 },
        { EOS_UI_LARGE, 26, 34, 32, 150, 52, 88 },
    };
    const int shorter = LV_MIN(eos_ui_width(), eos_ui_height()), longer = LV_MAX(eos_ui_width(), eos_ui_height());
    return &layouts[shorter < 200 ? EOS_UI_SMALL : shorter >= 320 && longer >= 480 ? EOS_UI_LARGE : EOS_UI_STANDARD];
}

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
    /* Grey until connected. The board's own network has another icon. */
    const bool connected = wifi.state == EOS_WIFI_CONNECTED;
    set_text(s_wifi, connected || wifi.state == EOS_WIFI_CONNECTING ? LV_SYMBOL_WIFI : wifi.ap_active ? LV_SYMBOL_UPLOAD : "");
    lv_obj_set_style_text_color(s_wifi, connected ? EOS_COLOR_TEXT : EOS_COLOR_MUTED, 0);
}

static void every_second(lv_timer_t *timer)
{
    refresh_status();
    if (s_screen->refresh) s_screen->refresh();
}

static void build_status_bar(lv_obj_t *root)
{
    lv_obj_t *bar = create_box(root, lv_pct(100), eos_ui_layout()->status_height);
    s_clock = lv_label_create(bar);
    lv_obj_align(s_clock, LV_ALIGN_LEFT_MID, 10, 0);
    lv_obj_t *right = create_box(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_align(right, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_set_flex_flow(right, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(right, 8, 0);
    s_sd = lv_label_create(right);
    s_wifi = lv_label_create(right);
    lv_label_set_text(s_clock, "");
    lv_label_set_text(s_sd, "");
    lv_label_set_text(s_wifi, "");
}

/*
 * Above the three front buttons. Android's symbols say what holding a button down does, and the grey text what
 * a short press does.
 */
static void build_navigation_bar(lv_obj_t *root)
{
    static const char *const hints[] = { LV_SYMBOL_LEFT, "OK", LV_SYMBOL_RIGHT };
    static const lv_point_precise_t triangle[] = { { 10, 1 }, { 1, 6 }, { 10, 11 }, { 10, 1 } };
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
            lv_obj_set_style_line_width(s_icons[i], 2, 0);
            lv_obj_set_style_line_rounded(s_icons[i], true, 0);
            lv_obj_set_style_line_color(s_icons[i], EOS_COLOR_TEXT, 0);
        } else {
            s_icons[i] = create_box(cell, 12, 12);
            lv_obj_set_style_border_width(s_icons[i], 2, 0);
            lv_obj_set_style_border_color(s_icons[i], EOS_COLOR_TEXT, 0);
            lv_obj_set_style_radius(s_icons[i], i == 1 ? LV_RADIUS_CIRCLE : 2, 0);
        }
        lv_obj_t *hint = lv_label_create(cell);
        lv_label_set_text(hint, hints[i]);
        lv_obj_set_style_text_color(hint, EOS_COLOR_MUTED, 0);
    }
}

static void build_frame(void)
{
    lv_obj_t *root = lv_screen_active();
    lv_obj_set_style_bg_color(root, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_bg_grad_color(root, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_text_color(root, EOS_COLOR_TEXT, 0);
    lv_obj_set_scrollable(root, false);
    build_status_bar(root);
    build_navigation_bar(root);
    s_title = lv_label_create(root);
    lv_obj_set_pos(s_title, 14, eos_ui_layout()->status_height + (eos_ui_layout()->title_height - lv_font_get_line_height(&eos_font_text)) / 2);
}

void eos_ui_navigation(bool shown)
{
    eos_buttons_navigate(shown);
    for (int i = 0; i < 3; i++) lv_obj_set_hidden(s_icons[i], !shown);
}

const eos_screen_t *eos_ui_current(void) { return s_screen; }

void eos_ui_show(const eos_screen_t *screen)
{
    eos_ui_text_field_leave();
    s_screen = screen;
    lv_obj_t *root = lv_screen_active();
    const eos_ui_layout_t *layout = eos_ui_layout();
    const int top = layout->status_height + (screen->title ? layout->title_height : 0);
    lv_label_set_text(s_title, screen->title ? screen->title : "");
    lv_obj_set_style_bg_color(root, screen->wallpaper ? EOS_COLOR_WALLPAPER : EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_bg_grad_dir(root, screen->wallpaper ? LV_GRAD_DIR_VER : LV_GRAD_DIR_NONE, 0);
    lv_group_remove_all_objs(s_group);
    if (s_content) {
        /* The caller may be a callback of one of its children */
        lv_obj_set_hidden(s_content, true);
        lv_obj_delete_async(s_content);
    }
    s_content = create_box(root, lv_pct(100), eos_ui_height() - top - layout->navigation_height);
    lv_obj_set_y(s_content, top);
    screen->build(s_content);
    /* The arrow keys need the places right away. What got the focus before them scrolled to a wrong place. */
    lv_obj_update_layout(root);
    for (uint32_t i = 0; i < lv_obj_get_child_count(s_content); i++) lv_obj_scroll_to_y(lv_obj_get_child(s_content, i), 0, LV_ANIM_OFF);
    if (lv_group_get_focused(s_group)) lv_obj_scroll_to_view_recursive(lv_group_get_focused(s_group), LV_ANIM_OFF);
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

/* ---- Start ---- */

static int cmd_screen(int argc, char **argv)
{
    if (argc == 1) {
        printf("Brightness %d%%\n", eos_display_brightness());
        return 0;
    }
    char *end;
    const long percent = strtol(argv[1], &end, 10);
    if (argc == 2 && end != argv[1] && !*end && eos_display_set_brightness(percent) == ESP_OK) return 0;
    printf("usage: screen [brightness: 0 to 100]\n");
    return 2;
}

esp_err_t eos_ui_start(void)
{
    esp_err_t err = eos_display_start();
    if (err != ESP_OK) return err;
    err = eos_term_init();
    if (err != ESP_OK) return err;
    const esp_console_cmd_t command = { .command = "screen", .help = "Show or set the brightness", .hint = "[0-100]", .func = cmd_screen };
    esp_console_cmd_register(&command);

    eos_display_lock();
    lv_display_t *display = lv_display_get_default();
    lv_display_set_theme(display, lv_theme_default_init(display, EOS_COLOR_ACCENT, EOS_COLOR_ACCENT, true, &eos_font_text));
    s_group = lv_group_create();
    lv_group_set_default(s_group);
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(indev, read_keys);
    lv_indev_set_group(indev, s_group);
    build_frame();
    eos_ui_navigation(true);
    eos_ui_home();
    lv_timer_create(every_second, 1000, NULL);
    eos_display_unlock();
    return ESP_OK;
}
