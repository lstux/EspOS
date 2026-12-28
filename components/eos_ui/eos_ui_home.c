/* The home screen, the installed apps, and the panel of the recent apps. */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_apps.h"
#include "eos_board.h"
#include "eos_display.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void show_apps(void);

static void open_screen(lv_event_t *event)
{
    void (*show)(void) = lv_event_get_user_data(event);
    show();
}

/* ---- Apps ---- */

#define RECENT_COUNT 4
static char s_recent[RECENT_COUNT][EOS_PATH_MAX];       /* latest first */
static char s_restarting_app[EOS_PATH_MAX];

static bool is_standalone(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && strcasecmp(dot, ".bin") == 0;
}

static void remember(const char *path)
{
    char copy[EOS_PATH_MAX];        /* it may be a line of the table */
    strlcpy(copy, path, sizeof(copy));
    int i = 0;
    while (i < RECENT_COUNT - 1 && strcmp(s_recent[i], copy) != 0) i++;
    memmove(s_recent[1], s_recent[0], i * sizeof(s_recent[0]));
    strlcpy(s_recent[0], copy, sizeof(s_recent[0]));
}

static void run(const char *path)
{
    char command[EOS_PATH_MAX + 16];
    snprintf(command, sizeof(command), "app run \"%s\"", path);
    remember(path);
    eos_ui_terminal();
    eos_term_shell_run(command);
}

static void run_restarting_app(lv_event_t *event) { run(s_restarting_app); }

static void build_confirmation(lv_obj_t *content)
{
    char text[EOS_PATH_MAX + 128];
    lv_obj_t *list = eos_ui_list(content);
    snprintf(text, sizeof(text), TXT_APP_REPLACES_OS, s_restarting_app);
    eos_ui_text(list, text);
    eos_ui_button(list, LV_SYMBOL_REFRESH, TXT_RESTART_ON_APP, NULL, run_restarting_app, NULL);
}

static void open_app(lv_event_t *event)
{
    static const eos_screen_t confirmation = { .title = TXT_RUN_APP, .build = build_confirmation, .back = show_apps };
    const char *path = lv_event_get_user_data(event);
    if (!is_standalone(path)) {
        run(path);
        return;
    }
    strlcpy(s_restarting_app, path, sizeof(s_restarting_app));
    eos_ui_show(&confirmation);
}

static void free_path(lv_event_t *event) { free(lv_event_get_user_data(event)); }

static void add_app(lv_obj_t *grid, const char *path)
{
    static const uint32_t colors[] = { 0x3E7BD6, 0xC2553D, 0x8A5CC9, 0xB57A1C, 0x2C8F9E, 0xB8437A };
    char *copy = strdup(path);
    if (!copy) return;
    char name[40];
    strlcpy(name, strrchr(path, '/') + 1, sizeof(name));
    char *dot = strrchr(name, '.');
    if (dot) *dot = '\0';
    /* The same app always has the same colour */
    unsigned sum = 0;
    for (const char *c = name; *c; c++) sum = sum * 31 + (unsigned char)*c;
    const char letter[] = { toupper((unsigned char)name[0]), '\0' };
    lv_obj_t *icon = eos_ui_icon(grid, letter, &eos_font_big, lv_color_hex(colors[sum % 6]), is_standalone(path) ? LV_SYMBOL_REFRESH : NULL,
                                 name, open_app, copy);
    lv_obj_add_event_cb(icon, free_path, LV_EVENT_DELETE, copy);
}

static void visit_app(const char *path, bool standalone, void *grid) { add_app(grid, path); }

static void build_apps(lv_obj_t *content)
{
    lv_obj_t *grid = eos_ui_icon_grid(content, eos_ui_width());
    lv_obj_set_height(grid, lv_pct(100));
    eos_apps_list(visit_app, grid);
    if (lv_obj_get_child_count(grid) == 0) eos_ui_text(grid, TXT_NO_APPS);
}

static void show_apps(void)
{
    static const eos_screen_t screen = { .title = TXT_APPS, .build = build_apps, .back = eos_ui_home };
    eos_ui_show(&screen);
}

/* ---- Home ---- */

static lv_obj_t *s_time, *s_date, *s_card;      /* NULL when the display has no room for it */
static uint32_t s_icons_left;

static void set_text(lv_obj_t *label, const char *text)
{
    if (label && strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void refresh_home(void)
{
    char text[160];
    set_text(s_time, eos_ui_time(text, sizeof(text), "%H:%M") ? text : "EspOS");
    set_text(s_date, eos_ui_date(text, sizeof(text)) ? text : eos_board()->name);
    if (!s_card) return;
    char network[EOS_WIFI_SSID_SIZE];
    eos_ui_wifi_summary(network, sizeof(network));
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    eos_info_t info;
    eos_info(&info);
    snprintf(text, sizeof(text), LV_SYMBOL_WIFI "  %s\n%s\n" LV_SYMBOL_DRIVE "  " TXT_FREE_KB, network,
             wifi.state == EOS_WIFI_CONNECTED ? wifi.ip : wifi.ap_active ? wifi.ap_ip : "", (unsigned)(info.ram_free >> 10));
    set_text(s_card, text);
}

static lv_obj_t *add_label(lv_obj_t *parent, const lv_font_t *font)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_label_set_text(label, "");
    return label;
}

static void visit_home_app(const char *path, bool standalone, void *grid)
{
    if (standalone || s_icons_left == 0) return;
    s_icons_left--;
    add_app(grid, path);
}

static void add_files_icon(lv_obj_t *grid)
{
    eos_ui_icon(grid, EOS_ICON_FILES, &eos_font_icons, EOS_COLOR_ICON, NULL, TXT_FILES, open_screen, eos_ui_files);
}

static void add_system_icons(lv_obj_t *grid)
{
    static const struct { const char *icon, *name; void (*show)(void); } items[] = {
        { EOS_ICON_TERMINAL, TXT_TERMINAL, eos_ui_terminal },
        { EOS_ICON_APPS, TXT_APPS, show_apps },
        { EOS_ICON_WIFI, TXT_WIFI, eos_ui_wifi },
        { EOS_ICON_SETTINGS, TXT_SETTINGS, eos_ui_settings },
    };
    for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
        lv_obj_t *icon = eos_ui_icon(grid, items[i].icon, &eos_font_icons, EOS_COLOR_ICON, NULL, items[i].name, open_screen, items[i].show);
        if (i == 0) lv_group_focus_obj(icon);
    }
}

/* The system's icons, then as many apps as there is room for */
static void add_all_icons(lv_obj_t *content, int x, int y, int width)
{
    const int height = lv_obj_get_style_height(content, 0) - y;
    lv_obj_t *grid = eos_ui_icon_grid(content, width);
    lv_obj_set_pos(grid, x, y);
    add_system_icons(grid);
    add_files_icon(grid);
    s_icons_left = LV_MAX(eos_ui_icon_columns(width) * (height / (eos_ui_icon_height() + 2)) - (int)lv_obj_get_child_count(grid), 0);
    eos_apps_list(visit_home_app, grid);
}

/*
 * The clock, a line with the files and some apps, and the system's icons at the bottom. In portrait, these don't fit
 * in one line: all the icons follow each other.
 */
static void build_standard_home(lv_obj_t *content)
{
    s_time = add_label(content, &eos_font_big);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 4);
    s_date = add_label(content, &eos_font_text);
    lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 38);
    if (eos_ui_width() < eos_ui_height()) {
        add_all_icons(content, 0, 66, eos_ui_width());
        return;
    }
    lv_obj_t *apps = eos_ui_icon_grid(content, eos_ui_width());
    lv_obj_align(apps, LV_ALIGN_BOTTOM_MID, 0, -eos_ui_icon_height() - 4);
    add_files_icon(apps);
    s_icons_left = eos_ui_icon_columns(eos_ui_width()) - 1;
    eos_apps_list(visit_home_app, apps);
    lv_obj_t *dock = eos_ui_icon_grid(content, eos_ui_width());
    lv_obj_align(dock, LV_ALIGN_BOTTOM_MID, 0, 0);
    add_system_icons(dock);
}

/* The clock and the state of the board, next to the icons, or above them on an upright display */
static void build_large_home(lv_obj_t *content)
{
    const bool wide = eos_ui_width() > eos_ui_height();
    const int side = wide ? eos_ui_width() * 2 / 5 : eos_ui_width(), top = wide ? 0 : 170;
    lv_obj_t *widgets = eos_ui_list(content);
    lv_obj_set_size(widgets, side, wide ? lv_pct(100) : top);
    lv_obj_set_style_pad_all(widgets, 16, 0);
    s_time = add_label(widgets, &eos_font_big);
    s_date = add_label(widgets, &eos_font_text);
    s_card = add_label(widgets, &eos_font_text);
    lv_obj_set_width(s_card, lv_pct(100));
    lv_obj_set_style_margin_top(s_card, 12, 0);
    lv_obj_set_style_pad_all(s_card, 12, 0);
    lv_obj_set_style_radius(s_card, 14, 0);
    lv_obj_set_style_bg_color(s_card, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(s_card, LV_OPA_70, 0);

    add_all_icons(content, wide ? side : 0, top + 8, wide ? eos_ui_width() - side : eos_ui_width());
}

static void build_home(lv_obj_t *content)
{
    s_time = s_date = s_card = NULL;
    switch (eos_ui_layout()->level) {
        case EOS_UI_SMALL: {
            lv_obj_t *grid = eos_ui_icon_grid(content, eos_ui_width());
            lv_obj_set_height(grid, lv_pct(100));
            add_system_icons(grid);
            add_files_icon(grid);
            break;
        }
        case EOS_UI_STANDARD: build_standard_home(content); break;
        case EOS_UI_LARGE: build_large_home(content); break;
    }
    refresh_home();
}

void eos_ui_home(void)
{
    static const eos_screen_t screen = { .wallpaper = true, .build = build_home, .refresh = refresh_home };
    eos_ui_show(&screen);
}

/* ---- Recent apps ---- */

static const eos_screen_t *s_below;

static void leave_recents(void) { eos_ui_show(s_below); }

/* A rounded button of the quick settings */
static lv_obj_t *add_tile(lv_obj_t *row, const char *icon, const char *text, lv_event_cb_t clicked)
{
    /* Two next to each other, or one per line on a small display */
    const int width = eos_ui_layout()->level == EOS_UI_SMALL ? eos_ui_width() - 16 : (eos_ui_width() - 24) / 2;
    lv_obj_t *tile = lv_button_create(row);
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, width, 40);
    lv_obj_set_style_radius(tile, 20, 0);
    lv_obj_set_style_bg_color(tile, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(tile, EOS_COLOR_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_text_color(tile, EOS_COLOR_ON_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_color(tile, EOS_COLOR_ACCENT, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(tile, EOS_COLOR_ON_ACCENT, LV_STATE_PRESSED);
    lv_obj_t *image = lv_label_create(tile);
    lv_obj_set_style_text_font(image, &eos_font_icons, 0);
    lv_label_set_text(image, icon);
    lv_obj_align(image, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *label = lv_label_create(tile);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(label, width - 42, lv_font_get_line_height(&eos_font_text));
    lv_obj_align(label, LV_ALIGN_LEFT_MID, 38, 0);
    lv_label_set_text(label, text);
    lv_obj_add_event_cb(tile, clicked, LV_EVENT_CLICKED, NULL);
    return tile;
}

static void open_wifi(lv_event_t *event) { eos_ui_wifi(); }

static void change_brightness(lv_event_t *event)
{
    lv_label_set_text_fmt(lv_obj_get_child(lv_event_get_current_target(event), 1), "%d %%", eos_ui_next_brightness());
}

static void build_recents(lv_obj_t *content)
{
    char text[64];
    lv_obj_t *list = eos_ui_list(content);
    lv_obj_set_style_pad_top(list, 4, 0);

    lv_obj_t *tiles = lv_obj_create(list);
    lv_obj_remove_style_all(tiles);
    lv_obj_set_size(tiles, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(tiles, 8, 0);
    eos_ui_wifi_summary(text, sizeof(text));
    lv_obj_t *wifi_tile = add_tile(tiles, EOS_ICON_WIFI, text, open_wifi);
    snprintf(text, sizeof(text), "%d %%", eos_display_brightness());
    add_tile(tiles, EOS_ICON_BRIGHTNESS, text, change_brightness);

    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    if (wifi.state == EOS_WIFI_CONNECTED || wifi.ap_active) {
        snprintf(text, sizeof(text), TXT_WEB_PAGE_URL, wifi.state == EOS_WIFI_CONNECTED ? wifi.ip : wifi.ap_ip);
        eos_ui_text(list, text);
    }
    eos_ui_text(list, s_recent[0][0] ? TXT_RECENT_APPS : TXT_NO_RECENT_APPS);
    lv_obj_t *grid = eos_ui_icon_grid(list, eos_ui_width());
    lv_obj_set_width(grid, lv_pct(100));
    lv_obj_set_style_pad_hor(grid, 0, 0);
    for (int i = 0; i < RECENT_COUNT && s_recent[i][0]; i++) add_app(grid, s_recent[i]);
    lv_group_focus_obj(s_recent[0][0] ? lv_obj_get_child(grid, 0) : wifi_tile);
}

void eos_ui_recents(void)
{
    static const eos_screen_t screen = { .build = build_recents, .back = leave_recents };
    if (eos_ui_current() == &screen) {
        leave_recents();
        return;
    }
    s_below = eos_ui_current();
    eos_ui_show(&screen);
}
