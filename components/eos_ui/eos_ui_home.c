/* The home screen, the installed apps, and the panel of the recent apps. */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_apps.h"
#include "eos_store.h"
#include "eos_audio.h"
#include "eos_board.h"
#include "eos_display.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void show_apps(void);
static lv_obj_t *add_label(lv_obj_t *parent, const lv_font_t *font);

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

void eos_ui_run_app(const char *path) { run(path); }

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

/* On the huge home a long press moves an icon: these open it on a short one, and not while editing */
static void short_open_screen(lv_event_t *event)
{
    if (!eos_ui_places_editing()) open_screen(event);
}

static void short_open_app(lv_event_t *event)
{
    if (!eos_ui_places_editing()) open_app(event);
}

static lv_obj_t *add_app(lv_obj_t *grid, const char *path)
{
    static const uint32_t colors[] = { 0x3E7BD6, 0xC2553D, 0x8A5CC9, 0xB57A1C, 0x2C8F9E, 0xB8437A };
    char *copy = strdup(path);
    if (!copy) return NULL;
    char name[48];
    strlcpy(name, strrchr(path, '/') + 1, sizeof(name));
    char *dot = strrchr(name, '.');
    if (dot) *dot = '\0';
    /* The same app always has the same colour */
    unsigned sum = 0;
    for (const char *c = name; *c; c++) sum = sum * 31 + (unsigned char)*c;
    const char letter[] = { toupper((unsigned char)name[0]), '\0' };
    /* The store's symbol on the huge displays, which have them; else the first letter */
    char symbol[8];
    uint32_t color = colors[sum % 6];
    const bool drawn = eos_ui_layout()->level == EOS_UI_HUGE && eos_store_icon(path, symbol, &color, name);
    lv_obj_t *icon = eos_ui_icon(grid, drawn ? symbol : letter, drawn ? eos_ui_layout()->icons : eos_ui_layout()->big, lv_color_hex(color),
                                 is_standalone(path) ? LV_SYMBOL_REFRESH : NULL, name, open_app, copy);
    lv_obj_add_event_cb(icon, free_path, LV_EVENT_DELETE, copy);
    return icon;
}

/* The apps that are part of the system */
static const struct { const char *icon, *name; uint32_t color; void (*show)(void); bool (*available)(void); } s_built_in[] = {
    { EOS_ICON_CALCULATOR, TXT_CALCULATOR, 0x5B6B8C, eos_ui_calc, NULL },
#if !CONFIG_EOS_UI_HUGE          /* on the large displays, an app of the store */
    { EOS_ICON_MINES, TXT_MINES, 0xC2553D, eos_ui_mines, NULL },
#endif
    { EOS_ICON_PAINT, TXT_PAINT, 0x3D8F7A, eos_ui_paint, eos_ui_paint_available },
#if CONFIG_EOS_AUDIO
    { EOS_ICON_MUSIC, TXT_AUDIO, 0xB8702A, eos_ui_music, eos_audio_present },
    { EOS_ICON_ALARM, TXT_ALARM, 0x8C3F6E, eos_ui_alarm, eos_audio_present },
#endif
#if CONFIG_EOS_UI_HUGE
    { EOS_ICON_IMAGES, TXT_IMAGES, 0x7A5AA8, eos_ui_images, eos_ui_images_available },
    { EOS_ICON_STORE, TXT_STORE, 0x2C8F5A, eos_ui_store, NULL },
#endif
};
#define BUILT_IN_COUNT (int)(sizeof(s_built_in) / sizeof(s_built_in[0]))

static bool built_in_shown(int i) { return !s_built_in[i].available || s_built_in[i].available(); }

static void add_built_in(lv_obj_t *grid, int i)
{
    eos_ui_icon(grid, s_built_in[i].icon, eos_ui_layout()->icons, lv_color_hex(s_built_in[i].color), NULL, s_built_in[i].name, open_screen, s_built_in[i].show);
}

static void visit_app(const char *path, bool standalone, void *grid) { add_app(grid, path); }

static void build_apps(lv_obj_t *content)
{
    lv_obj_t *grid = eos_ui_icon_grid(content, eos_ui_width());
    lv_obj_set_height(grid, lv_pct(100));
    eos_apps_list(visit_app, grid);
    const bool none = lv_obj_get_child_count(grid) == 0;
    for (int i = 0; i < BUILT_IN_COUNT; i++) if (built_in_shown(i)) add_built_in(grid, i);
    if (none) eos_ui_text(grid, TXT_NO_APPS);
}

static void show_apps(void)
{
    static const eos_screen_t screen = { .title = TXT_APPS, .build = build_apps, .back = eos_ui_home };
    eos_ui_show(&screen);
}

/* ---- Home ---- */

static lv_obj_t *s_time, *s_date, *s_card;      /* NULL when the display has no room for it */
static uint32_t s_icons_left;
static lv_obj_t *s_dots;                        /* one per page of a huge display */
static int s_page;

static void set_text(lv_obj_t *label, const char *text)
{
    if (label && strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

/* ---- What the machine is doing, on the huge displays: from what changes all the time to what hardly does ---- */

#define USAGE_MS 30000          /* the room of a large card takes a while to count */

typedef enum { ROW_CPU0, ROW_CPU1, ROW_RAM, ROW_PSRAM, ROW_DATA, ROW_SD, ROWS } row_t;

static lv_obj_t *s_row[ROWS], *s_value[ROWS], *s_gauge[ROWS];
static bool s_compact;          /* a lower display: two to a line, and only what is free */

/* @param used of 100 */
static void set_row(row_t row, const char *value, int used)
{
    if (!s_row[row]) return;
    lv_obj_set_hidden(s_row[row], used < 0);
    if (used < 0) return;
    set_text(s_value[row], value);
    lv_bar_set_value(s_gauge[row], used, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_gauge[row], used >= 90 ? lv_color_hex(0xe8604c) : used >= 70 ? lv_color_hex(0xf2c14e) : EOS_COLOR_ACCENT, LV_PART_INDICATOR);
}

/* The load of a core since the last time: what its idle task didn't get. -1 without the counters */
static int load_of(int core)
{
#if CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS
    static uint32_t idle[2], when[2];
    if (core >= portNUM_PROCESSORS) return -1;
    const uint32_t now = (uint32_t)portGET_RUN_TIME_COUNTER_VALUE(), counted = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(core);
    const uint32_t elapsed = now - when[core], rested = counted - idle[core];
    when[core] = now;
    idle[core] = counted;
    return elapsed ? LV_CLAMP(0, 100 - (int)(100ull * rested / elapsed), 100) : 0;
#else
    return -1;
#endif
}

static void memory_row(row_t row, uint32_t caps)
{
    const size_t total = heap_caps_get_total_size(caps), left = heap_caps_get_free_size(caps);
    char text[48];
    if (s_compact && total >= 4 * 1024 * 1024) snprintf(text, sizeof(text), TXT_SYSTEM_MB, (unsigned)(left >> 20));
    else if (s_compact) snprintf(text, sizeof(text), TXT_KB, (unsigned)(left >> 10));
    else if (total >= 4 * 1024 * 1024) snprintf(text, sizeof(text), TXT_SYSTEM_FREE_MB, (unsigned)(left >> 20), (unsigned)(total >> 20));
    else snprintf(text, sizeof(text), TXT_SYSTEM_FREE_KB, (unsigned)(left >> 10), (unsigned)(total >> 10));
    set_row(row, text, total ? (int)(100ull * (total - left) / total) : -1);
}

static void storage_row(row_t row, const char *path)
{
    static uint64_t total[2], used[2];
    static uint32_t counted[2];
    static bool mounted[2];
    const int which = row == ROW_SD;
    size_t count;
    const eos_mount_t *mounts;
    count = eos_fs_mounts(&mounts);
    bool there = false;
    for (size_t i = 0; i < count; i++) there |= mounts[i].mounted && !strcmp(mounts[i].path, path);
    if (there && (!mounted[which] || lv_tick_elaps(counted[which]) >= USAGE_MS)) {
        there = eos_fs_usage(path, &total[which], &used[which]) == ESP_OK;
        counted[which] = lv_tick_get();
    }
    mounted[which] = there;
    if (!there || !total[which]) {
        set_row(row, "", -1);
        return;
    }
    char text[48];
    const uint64_t left = total[which] - used[which];
    if (s_compact && total[which] >= 1ull << 30) {
        snprintf(text, sizeof(text), TXT_SYSTEM_GB, (unsigned)(left >> 30));
    } else if (s_compact) {
        snprintf(text, sizeof(text), TXT_SYSTEM_MB, (unsigned)(left >> 20));
    } else if (total[which] >= 1ull << 30) {
        /* In tenths */
        const unsigned room = (unsigned)(left * 10 >> 30), all = (unsigned)(total[which] * 10 >> 30);
        snprintf(text, sizeof(text), TXT_SYSTEM_FREE_GB, room / 10, room % 10, all / 10, all % 10);
    } else if (total[which] >= 4 << 20) {
        snprintf(text, sizeof(text), TXT_SYSTEM_FREE_MB, (unsigned)(left >> 20), (unsigned)(total[which] >> 20));
    } else {
        snprintf(text, sizeof(text), TXT_SYSTEM_FREE_KB, (unsigned)(left >> 10), (unsigned)(total[which] >> 10));
    }
    set_row(row, text, (int)(100 * used[which] / total[which]));
}

static void refresh_system(void)
{
    if (!s_row[ROW_RAM]) return;
    for (int core = 0; core < 2; core++) {
        const int load = load_of(core);
        char text[24];
        snprintf(text, sizeof(text), "%d %%", load);
        set_row(ROW_CPU0 + core, text, load);
    }
    memory_row(ROW_RAM, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    memory_row(ROW_PSRAM, MALLOC_CAP_SPIRAM);
    storage_row(ROW_DATA, "/data");
    storage_row(ROW_SD, "/sd");
}

static void add_system_card(lv_obj_t *parent)
{
    static const char *const names[ROWS] = { "CPU 0", "CPU 1", "RAM", "PSRAM", TXT_SYSTEM_DATA, TXT_SYSTEM_SD };
    /* Where there is no room for them: a chip, a memory bar, layers, a disk and a card */
    static const char *const icons[ROWS] = { "\xEF\x8B\x9B 0", "\xEF\x8B\x9B 1", "\xEF\x94\xB8", "\xEF\x97\xBD", LV_SYMBOL_DRIVE, LV_SYMBOL_SD_CARD };
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(card, eos_ui_px(7), 0);
    lv_obj_set_style_pad_row(card, eos_ui_px(2), 0);
    lv_obj_set_style_radius(card, eos_ui_px(14), 0);
    lv_obj_set_style_bg_color(card, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_70, 0);
    lv_obj_set_flex_flow(card, s_compact ? LV_FLEX_FLOW_ROW_WRAP : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_column(card, eos_ui_px(8), 0);
    lv_obj_set_scrollable(card, false);
    for (int i = 0; i < ROWS; i++) {
        s_row[i] = lv_obj_create(card);
        lv_obj_remove_style_all(s_row[i]);
        lv_obj_set_size(s_row[i], lv_pct(s_compact ? 47 : 100), lv_font_get_line_height(eos_ui_layout()->text) + eos_ui_px(2));
        lv_obj_set_scrollable(s_row[i], false);
        lv_obj_t *name = add_label(s_row[i], eos_ui_layout()->text);
        lv_label_set_text(name, s_compact ? icons[i] : names[i]);
        s_value[i] = add_label(s_row[i], eos_ui_layout()->text);
        lv_obj_align(s_value[i], LV_ALIGN_TOP_RIGHT, 0, 0);
        s_gauge[i] = lv_bar_create(s_row[i]);
        lv_obj_set_size(s_gauge[i], lv_pct(100), eos_ui_px(3));
        lv_obj_align(s_gauge[i], LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_bg_color(s_gauge[i], EOS_COLOR_BACKGROUND, 0);
        lv_obj_set_style_bg_opa(s_gauge[i], LV_OPA_COVER, 0);
        lv_obj_set_clickable(s_gauge[i], false);
    }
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
    const char *ip = wifi.state == EOS_WIFI_CONNECTED ? wifi.ip : wifi.ap_active ? wifi.ap_ip : "";
    /* With the gauges under it, the card is about the network alone */
    if (s_row[ROW_RAM]) snprintf(text, sizeof(text), LV_SYMBOL_WIFI "  %s\n%s", network, ip);
    else snprintf(text, sizeof(text), LV_SYMBOL_WIFI "  %s\n%s\n" LV_SYMBOL_DRIVE "  " TXT_FREE_KB, network, ip, (unsigned)(info.ram_free >> 10));
    set_text(s_card, text);
    refresh_system();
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
    eos_ui_icon(grid, EOS_ICON_FILES, eos_ui_layout()->icons, EOS_COLOR_ICON, NULL, TXT_FILES, open_screen, eos_ui_files);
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
        lv_obj_t *icon = eos_ui_icon(grid, items[i].icon, eos_ui_layout()->icons, EOS_COLOR_ICON, NULL, items[i].name, open_screen, items[i].show);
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
    for (int i = 0; i < BUILT_IN_COUNT && s_icons_left; i++) if (built_in_shown(i)) { add_built_in(grid, i); s_icons_left--; }
}

/*
 * The clock, a line with the files and some apps, and the system's icons at the bottom. In portrait, these don't fit
 * in one line: all the icons follow each other.
 */
static void build_standard_home(lv_obj_t *content)
{
    s_time = add_label(content, eos_ui_layout()->clock);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 4);
    s_date = add_label(content, eos_ui_layout()->text);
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
    for (int i = 0; i < BUILT_IN_COUNT && s_icons_left; i++) if (built_in_shown(i)) { add_built_in(apps, i); s_icons_left--; }
    lv_obj_t *dock = eos_ui_icon_grid(content, eos_ui_width());
    lv_obj_align(dock, LV_ALIGN_BOTTOM_MID, 0, 0);
    add_system_icons(dock);
}

static void add_card(lv_obj_t *parent)
{
    s_card = add_label(parent, eos_ui_layout()->text);
    lv_obj_set_width(s_card, lv_pct(100));
    lv_obj_set_style_margin_top(s_card, eos_ui_layout()->level == EOS_UI_HUGE ? 0 : eos_ui_px(12), 0);
    lv_obj_set_style_pad_all(s_card, eos_ui_px(eos_ui_layout()->level == EOS_UI_HUGE ? 7 : 12), 0);
    lv_obj_set_style_radius(s_card, eos_ui_px(14), 0);
    lv_obj_set_style_bg_color(s_card, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(s_card, LV_OPA_70, 0);
}

/* The clock and the state of the board, next to the icons, or above them on an upright display */
static void build_large_home(lv_obj_t *content)
{
    const bool wide = eos_ui_width() > eos_ui_height();
    const int side = wide ? eos_ui_width() * 2 / 5 : eos_ui_width(), top = wide ? 0 : 170;
    lv_obj_t *widgets = eos_ui_list(content);
    lv_obj_set_size(widgets, side, wide ? lv_pct(100) : top);
    lv_obj_set_style_pad_all(widgets, 16, 0);
    s_time = add_label(widgets, eos_ui_layout()->clock);
    s_date = add_label(widgets, eos_ui_layout()->text);
    add_card(widgets);
    add_all_icons(content, wide ? side : 0, top + 8, wide ? eos_ui_width() - side : eos_ui_width());
}

/* ---- Home of a huge display ---- */

static void show_page(int page)
{
    s_page = page;
    for (uint32_t i = 0; i < lv_obj_get_child_count(s_dots); i++) {
        lv_obj_set_style_bg_opa(lv_obj_get_child(s_dots, i), (int)i == page ? LV_OPA_COVER : LV_OPA_40, 0);
    }
}

static void pager_scrolled(lv_event_t *event)
{
    lv_obj_t *pager = lv_event_get_current_target(event);
    const int width = lv_obj_get_width(pager), page = (lv_obj_get_scroll_x(pager) + width / 2) / width;
    if (page != s_page && page >= 0 && page < (int)lv_obj_get_child_count(s_dots)) show_page(page);
}

/* The icons of the pages: the tools, the apps of the system, then those of /data and /sd */
static const struct { const char *id, *icon, *name; uint32_t color; void (*show)(void); } s_tools[] = {
    { "files", EOS_ICON_FILES, TXT_FILES, 0xD9902E, eos_ui_files },
    { "bluetooth", EOS_ICON_BLUETOOTH, "Bluetooth", 0x3E7BD6, eos_ui_bluetooth },
    { "gpio", EOS_ICON_CHIP, "GPIO", 0x3A9A62, eos_ui_gpio },
};
#define TOOL_COUNT (int)(sizeof(s_tools) / sizeof(s_tools[0]))
#define MOST_APPS 48

static char s_app_paths[MOST_APPS][EOS_PATH_MAX];
static int s_app_count, s_shown_built_in[BUILT_IN_COUNT], s_shown_count;

static void list_app(const char *path, bool standalone, void *unused)
{
    if (s_app_count >= MOST_APPS) return;
    strlcpy(s_app_paths[s_app_count++], path, EOS_PATH_MAX);
    eos_ui_places_add(path, true);
}

static void list_icons(void)
{
    static const char *const ids[] = { "calculator",
#if !CONFIG_EOS_UI_HUGE
        "mines",
#endif
        "paint",
#if CONFIG_EOS_AUDIO
        "audio", "alarm",
#endif
#if CONFIG_EOS_UI_HUGE
        "pictures", "store",
#endif
    };
    _Static_assert(sizeof(ids) / sizeof(ids[0]) == BUILT_IN_COUNT, "a name for each app of the system");
    eos_ui_places_start();
    for (int i = 0; i < TOOL_COUNT; i++) eos_ui_places_add(s_tools[i].id, false);
    s_shown_count = s_app_count = 0;
    for (int i = 0; i < BUILT_IN_COUNT; i++) {
        if (!built_in_shown(i)) continue;
        s_shown_built_in[s_shown_count++] = i;
        eos_ui_places_add(ids[i], false);
    }
    eos_apps_list(list_app, NULL);
}

static lv_obj_t *make_icon(lv_obj_t *grid, int index)
{
    if (index < TOOL_COUNT) {
        lv_obj_t *icon = eos_ui_icon(grid, s_tools[index].icon, eos_ui_layout()->icons, lv_color_hex(s_tools[index].color), NULL, s_tools[index].name, open_screen, s_tools[index].show);
        lv_obj_remove_event_cb(icon, open_screen);
        lv_obj_add_event_cb(icon, short_open_screen, LV_EVENT_SHORT_CLICKED, s_tools[index].show);
        return icon;
    }
    index -= TOOL_COUNT;
    if (index < s_shown_count) {
        const int i = s_shown_built_in[index];
        lv_obj_t *icon = eos_ui_icon(grid, s_built_in[i].icon, eos_ui_layout()->icons, lv_color_hex(s_built_in[i].color), NULL, s_built_in[i].name, open_screen, s_built_in[i].show);
        lv_obj_remove_event_cb(icon, open_screen);
        lv_obj_add_event_cb(icon, short_open_screen, LV_EVENT_SHORT_CLICKED, s_built_in[i].show);
        return icon;
    }
    const char *path = s_app_paths[index - s_shown_count];
    lv_obj_t *icon = add_app(grid, path);
    if (!icon) return eos_ui_icon(grid, "?", eos_ui_layout()->big, lv_color_hex(0x808080), NULL, "", open_screen, eos_ui_home);
    void *copy = NULL;
    for (uint32_t i = 0; i < lv_obj_get_event_count(icon); i++) {
        lv_event_dsc_t *event = lv_obj_get_event_dsc(icon, i);
        if (lv_event_dsc_get_cb(event) == open_app) copy = lv_event_dsc_get_user_data(event);
    }
    lv_obj_remove_event_cb(icon, open_app);
    lv_obj_add_event_cb(icon, short_open_app, LV_EVENT_SHORT_CLICKED, copy);
    return icon;
}

/* The clock and the state of the board, pages of icons, and the main icons in a bar at the bottom */
static void build_huge_home(lv_obj_t *content)
{
    static const struct { const char *icon; void (*show)(void); } main_icons[] = {
        { EOS_ICON_TERMINAL, eos_ui_terminal }, { EOS_ICON_APPS, show_apps }, { EOS_ICON_WIFI, eos_ui_wifi }, { EOS_ICON_SETTINGS, eos_ui_settings },
    };
    const int main_count = sizeof(main_icons) / sizeof(main_icons[0]);
    const bool wide = eos_ui_width() > eos_ui_height();
    const int height = lv_obj_get_style_height(content, 0), margin = eos_ui_layout()->icon_size / 7, dots = 24;
    const int dock_height = eos_ui_layout()->icon_size + 2 * margin;
    const int side = wide ? LV_MAX(eos_ui_width() * 7 / 20, 320) : eos_ui_width();

    lv_obj_t *dock = lv_obj_create(content);
    lv_obj_remove_style_all(dock);
    lv_obj_set_size(dock, main_count * eos_ui_layout()->icon_size + (main_count + 1) * 2 * margin, dock_height);
    lv_obj_align(dock, LV_ALIGN_BOTTOM_MID, wide ? side / 2 : 0, 0);
    lv_obj_set_style_radius(dock, 40, 0);
    lv_obj_set_style_bg_color(dock, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(dock, LV_OPA_60, 0);
    lv_obj_set_flex_flow(dock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dock, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_user_data(dock, (void *)(intptr_t)(eos_ui_layout()->icon_size + margin));      /* width of a cell */
    for (int i = 0; i < main_count; i++) {
        lv_obj_t *icon = eos_ui_icon(dock, main_icons[i].icon, eos_ui_layout()->icons, EOS_COLOR_ICON, NULL, NULL, open_screen, main_icons[i].show);
        lv_obj_set_height(icon, eos_ui_layout()->icon_size + 8);
        if (i == 0) lv_group_focus_obj(icon);
    }

    lv_obj_t *widgets = eos_ui_list(content);
    lv_obj_set_scrollable(widgets, false);
    lv_obj_set_style_pad_all(widgets, 16, 0);
    lv_obj_set_size(widgets, side, wide ? height : LV_SIZE_CONTENT);
    s_time = add_label(widgets, eos_ui_layout()->clock);
    s_date = add_label(widgets, eos_ui_layout()->text);
    add_card(widgets);
    s_compact = height < 500;
    add_system_card(widgets);
    refresh_home();
    lv_obj_update_layout(content);
    const int top = wide ? margin : lv_obj_get_height(widgets);

    const int pages_width = wide ? eos_ui_width() - side : side, pages_height = height - top - dock_height - dots;
    lv_obj_t *pager = lv_obj_create(content);
    lv_obj_remove_style_all(pager);
    lv_obj_set_pos(pager, wide ? side : 0, top);
    lv_obj_set_size(pager, pages_width, pages_height);
    lv_obj_set_flex_flow(pager, LV_FLEX_FLOW_ROW);
    lv_obj_set_scroll_dir(pager, LV_DIR_HOR);
    lv_obj_set_scroll_snap_x(pager, LV_SCROLL_SNAP_START);
    lv_obj_set_scroll_one(pager, true);
    lv_obj_set_scrollbar_mode(pager, LV_SCROLLBAR_MODE_OFF);
    list_icons();
    eos_ui_places_build(content, pager, dock, pages_width, pages_height, make_icon, eos_ui_home);

    s_dots = lv_obj_create(content);
    lv_obj_remove_style_all(s_dots);
    lv_obj_set_size(s_dots, pages_width, dots);
    lv_obj_set_pos(s_dots, wide ? side : 0, top + pages_height);
    lv_obj_set_flex_flow(s_dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_dots, 10, 0);
    const int count = lv_obj_get_child_count(pager);
    for (int i = 0; count > 1 && i < count; i++) {
        lv_obj_t *dot = lv_obj_create(s_dots);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 10, 10);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, EOS_COLOR_TEXT, 0);
    }
    show_page(s_page < count ? s_page : 0);
    /* Back to the page that was left */
    lv_obj_update_layout(pager);
    lv_obj_scroll_to_x(pager, s_page * pages_width, LV_ANIM_OFF);
    lv_obj_add_event_cb(pager, pager_scrolled, LV_EVENT_SCROLL, NULL);
}

static void build_home(lv_obj_t *content)
{
    s_time = s_date = s_card = NULL;
    memset(s_row, 0, sizeof(s_row));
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
        case EOS_UI_HUGE: build_huge_home(content); break;
    }
    refresh_home();
}

void eos_ui_home(void)
{
    static const eos_screen_t screen = { .wallpaper = true, .build = build_home, .refresh = refresh_home, .leave = eos_ui_places_leave };
    eos_ui_show(&screen);
}

/* ---- Recent apps ---- */

static const eos_screen_t *s_below;

static void leave_recents(void) { eos_ui_show(s_below); }

/* A rounded button of the quick settings */
static lv_obj_t *add_tile(lv_obj_t *row, const char *icon, const char *text, lv_event_cb_t clicked)
{
    /* Two next to each other, or one per line on a small display */
    const int width = eos_ui_layout()->level == EOS_UI_SMALL ? eos_ui_width() - 16 : (eos_ui_width() - 3 * eos_ui_px(8)) / 2;
    const int height = eos_ui_px(40), text_x = height * 19 / 20 + (eos_ui_layout()->level == EOS_UI_HUGE ? 32 : 0);
    lv_obj_t *tile = lv_button_create(row);
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, width, height);
    lv_obj_set_style_radius(tile, height / 2, 0);
    lv_obj_set_style_bg_color(tile, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(tile, EOS_COLOR_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_text_color(tile, EOS_COLOR_ON_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_color(tile, EOS_COLOR_ACCENT, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(tile, EOS_COLOR_ON_ACCENT, LV_STATE_PRESSED);
    lv_obj_t *image = lv_label_create(tile);
    lv_obj_set_style_text_font(image, eos_ui_layout()->icons, 0);
    lv_label_set_text(image, icon);
    lv_obj_align(image, LV_ALIGN_LEFT_MID, eos_ui_px(8) + (text_x - height * 19 / 20) / 3, 0);
    lv_obj_t *label = lv_label_create(tile);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(label, width - text_x - 4, lv_font_get_line_height(eos_ui_layout()->text));
    lv_obj_align(label, LV_ALIGN_LEFT_MID, text_x, 0);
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
    lv_obj_set_style_pad_top(list, eos_ui_px(4), 0);

    lv_obj_t *tiles = lv_obj_create(list);
    lv_obj_remove_style_all(tiles);
    lv_obj_set_size(tiles, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(tiles, eos_ui_px(8), 0);
    eos_ui_wifi_summary(text, sizeof(text));
    lv_obj_t *wifi_tile = add_tile(tiles, EOS_ICON_WIFI, text, open_wifi);
    if (eos_ui_touch()) {
        eos_ui_sliders(list);
    } else {
        snprintf(text, sizeof(text), "%d %%", eos_display_brightness());
        add_tile(tiles, EOS_ICON_BRIGHTNESS, text, change_brightness);
    }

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
