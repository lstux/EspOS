/* The frame of the graphical interface: title bar, content, button hints, and where the keys go. */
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

#define BAR_HEIGHT 22
#define SCROLL_STEP 40

static const eos_screen_t *s_screen;
static lv_obj_t *s_title, *s_status, *s_content, *s_hints[3];
static lv_group_t *s_group;
static uint32_t s_pending_key;      /* LVGL key to report as released */

/* ---- Frame ---- */

static lv_obj_t *create_bar(lv_align_t align)
{
    lv_obj_t *bar = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, lv_pct(100), BAR_HEIGHT);
    lv_obj_align(bar, align, 0, 0);
    lv_obj_set_style_bg_color(bar, EOS_COLOR_BAR, 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(bar, EOS_COLOR_MUTED, 0);
    return bar;
}

static void refresh_status(void)
{
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    const char *network = wifi.state == EOS_WIFI_CONNECTED ? wifi.ip : wifi.state == EOS_WIFI_CONNECTING ? "..." : wifi.ap_active ? wifi.ap_ssid : "";
    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    bool sd = false;
    for (size_t i = 0; i < count; i++) sd |= mounts[i].mounted && strcmp(mounts[i].path, "/sd") == 0;
    char text[64];
    snprintf(text, sizeof(text), "%s%s%s", sd ? LV_SYMBOL_SD_CARD "  " : "", network[0] ? LV_SYMBOL_WIFI " " : "", network);
    if (strcmp(lv_label_get_text(s_status), text) != 0) lv_label_set_text(s_status, text);
}

static void every_second(lv_timer_t *timer)
{
    refresh_status();
    if (s_screen->refresh) s_screen->refresh();
}

static void build_frame(void)
{
    lv_obj_t *root = lv_screen_active();
    lv_obj_set_style_bg_color(root, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_text_color(root, EOS_COLOR_TEXT, 0);
    lv_obj_set_scrollable(root, false);

    lv_obj_t *top = create_bar(LV_ALIGN_TOP_MID);
    s_title = lv_label_create(top);
    lv_obj_set_style_text_color(s_title, EOS_COLOR_TEXT, 0);
    lv_obj_align(s_title, LV_ALIGN_LEFT_MID, 8, 0);
    s_status = lv_label_create(top);
    lv_obj_align(s_status, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_label_set_text(s_status, "");

    /* Above the three front buttons */
    lv_obj_t *bottom = create_bar(LV_ALIGN_BOTTOM_MID);
    for (int i = 0; i < 3; i++) {
        s_hints[i] = lv_label_create(bottom);
        lv_obj_align(s_hints[i], LV_ALIGN_CENTER, (i - 1) * 95, 0);
    }
}

void eos_ui_show(const eos_screen_t *screen)
{
    s_screen = screen;
    lv_label_set_text(s_title, screen->title);
    for (int i = 0; i < 3; i++) lv_label_set_text(s_hints[i], screen->hints[i]);
    lv_group_remove_all_objs(s_group);
    if (s_content) {
        /* The caller may be a callback of one of its children */
        lv_obj_set_hidden(s_content, true);
        lv_obj_delete_async(s_content);
    }
    s_content = lv_obj_create(lv_screen_active());
    lv_obj_remove_style_all(s_content);
    lv_obj_set_size(s_content, lv_pct(100), lv_display_get_vertical_resolution(NULL) - 2 * BAR_HEIGHT);
    lv_obj_align(s_content, LV_ALIGN_TOP_MID, 0, BAR_HEIGHT);
    screen->build(s_content);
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
    eos_ui_home();
    lv_timer_create(every_second, 1000, NULL);
    eos_display_unlock();
    return ESP_OK;
}
