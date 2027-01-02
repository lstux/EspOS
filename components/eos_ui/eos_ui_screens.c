#include "eos_ui_priv.h"
#include "eos_audio.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_board.h"
#include "eos_display.h"
#include "eos_net.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* ---- Terminal ---- */

static lv_obj_t *s_keys;        /* the on-screen keyboard. Only valid while the terminal is shown. */

static void fit_terminal(lv_obj_t *terminal)
{
    const bool typing = s_keys && !lv_obj_is_hidden(s_keys);
    lv_obj_set_height(terminal, lv_obj_get_content_height(lv_obj_get_parent(terminal)) - (typing ? eos_ui_layout()->keyboard_height : 0));
    lv_obj_update_layout(terminal);
}

/* Dragging the text scrolls it, and a touch shows or hides the keyboard */
static void terminal_touched(lv_event_t *event)
{
    static int moved, total;
    lv_obj_t *terminal = lv_event_get_current_target(event);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        moved = total = 0;
    } else if (lv_event_get_code(event) == LV_EVENT_PRESSING) {
        lv_point_t step;
        lv_indev_get_vect(lv_indev_active(), &step);
        moved += step.y;
        total += LV_ABS(step.y);
        const int lines = moved / eos_term_line_height();
        if (lines) eos_term_scroll(lines);
        moved -= lines * eos_term_line_height();
    } else if (total < eos_term_line_height()) {
        lv_obj_set_hidden(s_keys, !lv_obj_is_hidden(s_keys));
        fit_terminal(terminal);
    }
}

static void build_terminal(lv_obj_t *content)
{
    lv_obj_t *terminal = eos_term_create(content);
    s_keys = NULL;
    if (!eos_ui_touch()) return;
    s_keys = eos_ui_keyboard(content, 0, NULL, eos_term_shell_key);
    lv_obj_update_layout(content);
    lv_obj_set_scrollable(content, false);
    lv_obj_add_event_cb(terminal, terminal_touched, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(terminal, terminal_touched, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(terminal, terminal_touched, LV_EVENT_CLICKED, NULL);
    fit_terminal(terminal);
}

static bool terminal_key(eos_key_t key)
{
    switch (key) {
        case EOS_KEY_START: case EOS_KEY_SELECT: return false;
        case EOS_KEY_BACK:
            if (!eos_term_shell_waits()) return false;
            eos_term_shell_key(key);        /* ends the command's input */
            return true;
        case EOS_KEY_PREV: case EOS_KEY_PAGE_UP: eos_term_scroll(5); return true;
        case EOS_KEY_PAGE_DOWN: eos_term_scroll(-5); return true;
        case EOS_KEY_NEXT:
            if (eos_term_shell_waits()) eos_term_shell_key(key);
            else eos_term_scroll(-5);
            return true;
        default: eos_term_shell_key(key); return true;
    }
}

void eos_ui_terminal(void)
{
    static const eos_screen_t screen = {
        .build = build_terminal, .key = terminal_key, .back = eos_ui_home,
    };
    eos_ui_show(&screen);
    if (eos_term_shell_start() != ESP_OK) {
        static const char error[] = TXT_NO_TERMINAL_MEMORY;
        eos_term_write(error, sizeof(error) - 1);
    }
}

/* ---- WiFi ---- */

#define MAX_NETWORKS 16

typedef enum { SCAN_IDLE, SCAN_RUNNING, SCAN_DONE, SCAN_FAILED } scan_state_t;

static volatile scan_state_t s_scan;
static eos_wifi_network_t *s_networks;
static uint16_t s_network_count;
static lv_obj_t *s_wifi_list, *s_wifi_state;
static char s_chosen[EOS_WIFI_SSID_SIZE];

static const eos_screen_t s_wifi_screen;

static void scan_task(void *arg)
{
    s_network_count = MAX_NETWORKS;
    s_scan = eos_wifi_scan(s_networks, &s_network_count) == ESP_OK ? SCAN_DONE : SCAN_FAILED;
    vTaskDelete(NULL);
}

static void start_scan(lv_event_t *event)
{
    if (s_scan == SCAN_RUNNING) return;
    if (!s_networks) s_networks = malloc(MAX_NETWORKS * sizeof(*s_networks));
    s_scan = SCAN_RUNNING;
    if (!s_networks || xTaskCreate(scan_task, "wifi_scan", 4096, NULL, 3, NULL) != pdPASS) s_scan = SCAN_FAILED;
    eos_ui_show(&s_wifi_screen);
}

static void join(const char *password)
{
    if (eos_wifi_connect(s_chosen, password) == ESP_OK) {
        s_scan = SCAN_IDLE;
        eos_ui_show(&s_wifi_screen);
        return;
    }
    if (s_wifi_state) lv_label_set_text(s_wifi_state, TXT_PASSWORD_TOO_SHORT);
}

static void build_password(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    char text[96];
    snprintf(text, sizeof(text), TXT_PASSWORD_OF, s_chosen);
    s_wifi_state = eos_ui_text(list, text);
    lv_obj_t *field = eos_ui_text_field(list, "", join);
    lv_obj_set_width(field, lv_pct(100));
}

static void choose_network(lv_event_t *event)
{
    static const eos_screen_t screen = {
        .title = TXT_WIFI, .pane = EOS_PANE_WIFI, .build = build_password, .back = eos_ui_wifi,
    };
    const eos_wifi_network_t *network = &s_networks[(intptr_t)lv_event_get_user_data(event)];
    strlcpy(s_chosen, network->ssid, sizeof(s_chosen));
    if (network->secured) eos_ui_show(&screen);
    else join("");
}

static void forget(lv_event_t *event)
{
    eos_wifi_forget();
    eos_ui_show(&s_wifi_screen);
}

static void refresh_wifi(void)
{
    static scan_state_t shown;
    if (shown != s_scan) {
        shown = s_scan;
        if (shown == SCAN_DONE || shown == SCAN_FAILED) {
            eos_ui_show(&s_wifi_screen);
            return;
        }
    }
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    char text[160];
    if (wifi.state == EOS_WIFI_CONNECTED) snprintf(text, sizeof(text), TXT_CONNECTED_TO, wifi.ssid, wifi.ip);
    else if (wifi.state == EOS_WIFI_CONNECTING) snprintf(text, sizeof(text), TXT_CONNECTING_TO, wifi.ssid, wifi.last_error ? TXT_CONNECTING_FAILED : "...");
    else snprintf(text, sizeof(text), TXT_NO_SAVED_NETWORK);
    if (wifi.ap_active) {
        const size_t len = strlen(text);
        snprintf(text + len, sizeof(text) - len, TXT_BOARD_NETWORK, wifi.ap_ssid);
    }
    if (strcmp(lv_label_get_text(s_wifi_state), text) != 0) lv_label_set_text(s_wifi_state, text);
}

static void wifi_deleted(lv_event_t *event)
{
    if (lv_event_get_target(event) == s_wifi_state) s_wifi_state = NULL;
}

static void build_wifi(lv_obj_t *content)
{
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    s_wifi_list = eos_ui_list(content);
    s_wifi_state = eos_ui_text(s_wifi_list, "");
    lv_obj_add_event_cb(s_wifi_state, wifi_deleted, LV_EVENT_DELETE, NULL);
    eos_ui_button(s_wifi_list, LV_SYMBOL_REFRESH, s_scan == SCAN_RUNNING ? TXT_SEARCHING : TXT_SEARCH, NULL, start_scan, NULL);
    if (s_scan == SCAN_DONE) {
        for (int i = 0; i < s_network_count; i++) {
            char text[32];
            snprintf(text, sizeof(text), "%s, %d dBm", s_networks[i].secured ? TXT_SECURED : TXT_OPEN, s_networks[i].rssi);
            lv_obj_t *button = eos_ui_button(s_wifi_list, LV_SYMBOL_WIFI, s_networks[i].ssid, text, choose_network, (void *)(intptr_t)i);
            if (i == 0) lv_group_focus_obj(button);
        }
        if (s_network_count == 0) eos_ui_text(s_wifi_list, TXT_NO_NETWORK_FOUND);
    }
    if (s_scan == SCAN_FAILED) eos_ui_text(s_wifi_list, TXT_SCAN_FAILED);
    if (wifi.ssid[0]) eos_ui_button(s_wifi_list, LV_SYMBOL_TRASH, TXT_FORGET_NETWORK, NULL, forget, NULL);
    refresh_wifi();
}

static const eos_screen_t s_wifi_screen = {
    .title = TXT_WIFI, .pane = EOS_PANE_WIFI, .build = build_wifi, .refresh = refresh_wifi, .back = eos_ui_home,
};

void eos_ui_wifi(void) { eos_ui_show(&s_wifi_screen); }

/* ---- About the board ---- */

#define ROW_PADDING eos_ui_px(14)
#define ROW_VALUE_X eos_ui_px(105)

static void add_row(lv_obj_t *list, const char *name, const char *format, ...)
{
    char value[96];
    va_list args;
    va_start(args, format);
    vsnprintf(value, sizeof(value), format, args);
    va_end(args);
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(row, eos_ui_px(3), 0);
    lv_obj_t *left = lv_label_create(row);
    lv_label_set_text(left, name);
    lv_obj_set_style_text_color(left, EOS_COLOR_MUTED, 0);
    lv_obj_t *right = lv_label_create(row);
    lv_label_set_text(right, value);
    /* Under its name when there is no room for it on the right */
    lv_point_t size;
    lv_text_get_size(&size, value, eos_ui_layout()->text, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (eos_ui_layout()->level == EOS_UI_SMALL || ROW_VALUE_X + size.x > eos_ui_content_width() - 2 * ROW_PADDING) {
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_width(right, lv_pct(100));
    } else {
        lv_obj_set_x(right, ROW_VALUE_X);
    }
}

static void build_info(lv_obj_t *content)
{
    static const char *const faces[] = TXT_FACE_NAMES;
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(content, ROW_PADDING, 0);
    eos_info_t info;
    eos_info(&info);
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    char password[EOS_WIFI_PASSWORD_SIZE] = "";
    eos_password_get(password, sizeof(password));
    add_row(content, TXT_BOARD, "%s", info.board);
    add_row(content, "EspOS", "%s", eos_version());
    add_row(content, TXT_CHIP, TXT_CHIP_REV, info.chip, info.chip_revision / 100, info.chip_revision % 100);
    add_row(content, "Flash", TXT_MB, (unsigned)(info.flash_size >> 20));
    if (info.psram_size) add_row(content, "PSRAM", TXT_MB, (unsigned)(info.psram_size >> 20));
    add_row(content, TXT_FREE_RAM, TXT_KB, (unsigned)(info.ram_free >> 10));
    add_row(content, TXT_APP_CODE, TXT_AT_MOST_KB, (unsigned)(info.exec_largest >> 10));
    add_row(content, TXT_FACE, "%s", faces[eos_face_type()]);
    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    for (size_t i = 0; i < count; i++) {
        uint64_t total, used;
        if (!mounts[i].mounted || eos_fs_usage(mounts[i].path, &total, &used) != ESP_OK) continue;
        add_row(content, mounts[i].path, TXT_DISK_FREE, (unsigned)((total - used) >> 20), (unsigned)(total >> 20));
    }
    if (wifi.state == EOS_WIFI_CONNECTED) add_row(content, TXT_WEB_PAGE, "http://%s", wifi.ip);
    if (wifi.ap_active) add_row(content, TXT_NETWORK, "%s", wifi.ap_ssid);
    if (wifi.ap_active) add_row(content, TXT_WEB_PAGE, "http://%s", wifi.ap_ip);
    add_row(content, TXT_ACCOUNT, "admin");
    add_row(content, TXT_PASSWORD, "%s", password);
}

static void show_info(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = TXT_ABOUT_TITLE, .pane = EOS_PANE_ABOUT, .build = build_info, .back = eos_ui_leave_settings };
    eos_ui_show(&screen);
}

/* ---- Settings ---- */

static lv_obj_t *s_name_message;

static void save_name(const char *name)
{
    if (eos_net_set_hostname(name) != ESP_OK) lv_label_set_text(s_name_message, TXT_NAME_RULES);
    else if (eos_ui_two_panes()) eos_ui_show(eos_ui_current());         /* with the new name in the list */
    else eos_ui_settings();
}

static void build_name(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    s_name_message = eos_ui_text(list, TXT_NAME_HINT);
    eos_net_settings_t net;
    eos_net_get(&net);
    lv_obj_t *field = eos_ui_text_field(list, "", save_name);
    lv_obj_set_width(field, lv_pct(100));
    lv_textarea_set_text(field, net.hostname);
}

static void show_name(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = TXT_NAME_TITLE, .pane = EOS_PANE_NAME, .build = build_name, .back = eos_ui_leave_settings };
    eos_ui_show(&screen);
}

static void change_brightness(lv_event_t *event)
{
    char text[16];
    snprintf(text, sizeof(text), "%d %%", eos_ui_next_brightness());
    eos_ui_button_set_detail(lv_event_get_current_target(event), text);
}

static void open_wifi(lv_event_t *event) { eos_ui_wifi(); }
#if CONFIG_EOS_UPDATE
static void open_update(lv_event_t *event) { eos_ui_update(); }
#endif

static void open_bluetooth(lv_event_t *event) { eos_ui_bluetooth(); }

static void open_gpio(lv_event_t *event) { eos_ui_gpio(); }

static void open_theme(lv_event_t *event) { eos_ui_theme(); }

static void turn_screen(lv_event_t *event)
{
    const bool portrait = lv_event_get_user_data(event) != NULL;
    if (portrait == eos_screen_portrait()) {
        if (!eos_ui_two_panes()) eos_ui_settings();
    } else if (eos_screen_save_portrait(portrait) == ESP_OK) esp_restart();
}

static void resume_editor(lv_event_t *event) { eos_ui_edit(eos_ui_edit_unsaved()); }

static void build_orientation(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    const char *unsaved = eos_ui_edit_unsaved();
    if (unsaved) {
        lv_label_set_text_fmt(eos_ui_text(list, ""), TXT_ORIENTATION_UNSAVED, unsaved);
        eos_ui_button(list, LV_SYMBOL_EDIT, TXT_KEEP_EDITING, NULL, resume_editor, NULL);
        return;
    }
    eos_ui_text(list, TXT_ORIENTATION_HINT);
    const bool portrait = eos_screen_portrait();
    lv_obj_t *buttons[] = {
        eos_ui_button(list, portrait ? "" : LV_SYMBOL_OK, TXT_LANDSCAPE, NULL, turn_screen, NULL),
        eos_ui_button(list, portrait ? LV_SYMBOL_OK : "", TXT_PORTRAIT, NULL, turn_screen, (void *)1),
    };
    lv_group_focus_obj(buttons[portrait]);
}

static void open_orientation(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = TXT_ORIENTATION, .pane = EOS_PANE_ORIENTATION, .build = build_orientation, .back = eos_ui_leave_settings };
    eos_ui_show(&screen);
}

static void calibrate(lv_event_t *event) { eos_ui_calibrate(); }

static void power_off(lv_event_t *event)
{
    eos_fs_sd_unmount();
    eos_board_power_off();
}

static lv_obj_t *s_network;     /* the detail of the first entry, while the list is next to another one */

static void highlight(lv_obj_t *button)
{
    lv_obj_set_style_bg_color(button, lv_color_mix(EOS_COLOR_ACCENT, EOS_COLOR_SURFACE, LV_OPA_40), 0);
    lv_obj_update_layout(lv_obj_get_parent(button));
    lv_obj_scroll_to_view(button, LV_ANIM_OFF);
}

#if CONFIG_EOS_AUDIO
/* Each press goes up a step, and back to silence after the loudest */
static void change_volume(lv_event_t *event)
{
    static const int steps[] = { 0, 20, 40, 60, 80, 100 };
    int next = steps[0];
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        if (steps[i] > eos_audio_volume()) {
            next = steps[i];
            break;
        }
    }
    eos_audio_set_volume(next);
    char text[16];
    snprintf(text, sizeof(text), "%d %%", eos_audio_volume());
    eos_ui_button_set_detail(lv_event_get_current_target(event), text);
}
#endif

void eos_ui_settings_list(lv_obj_t *parent, eos_ui_pane_t current)
{
    char text[64];
    lv_obj_t *buttons[EOS_PANE_ABOUT + 1] = { NULL };
    lv_obj_t *list = eos_ui_list(parent);
    if (current) lv_obj_set_style_pad_ver(list, eos_ui_px(6), 0);
    eos_ui_wifi_summary(text, sizeof(text));
    s_network = buttons[EOS_PANE_WIFI] = eos_ui_button(list, LV_SYMBOL_WIFI, TXT_WIFI, text, open_wifi, NULL);
    if (eos_ui_bluetooth_summary(text, sizeof(text))) {
        buttons[EOS_PANE_BLUETOOTH] = eos_ui_button(list, LV_SYMBOL_BLUETOOTH, "Bluetooth", text, open_bluetooth, NULL);
    }
    if (eos_ui_touch()) {
        eos_ui_sliders(list);
    } else {
        snprintf(text, sizeof(text), "%d %%", eos_display_brightness());
        eos_ui_button(list, LV_SYMBOL_EYE_OPEN, TXT_BRIGHTNESS, text, change_brightness, NULL);
#if CONFIG_EOS_AUDIO
        if (eos_audio_present()) {
            snprintf(text, sizeof(text), "%d %%", eos_audio_volume());
            eos_ui_button(list, LV_SYMBOL_VOLUME_MAX, TXT_VOLUME, text, change_volume, NULL);
        }
#endif
    }
    eos_ui_theme_summary(text, sizeof(text));
    buttons[EOS_PANE_COLOURS] = eos_ui_button(list, LV_SYMBOL_TINT, TXT_COLOURS, text, open_theme, NULL);
    if (eos_screen_can_turn()) {
        buttons[EOS_PANE_ORIENTATION] = eos_ui_button(list, LV_SYMBOL_LOOP, TXT_ORIENTATION, eos_screen_portrait() ? TXT_PORTRAIT : TXT_LANDSCAPE,
                                                      open_orientation, NULL);
    }
    eos_net_settings_t net;
    eos_net_get(&net);
    snprintf(text, sizeof(text), "%s.local", net.hostname);
    buttons[EOS_PANE_NAME] = eos_ui_button(list, LV_SYMBOL_EDIT, TXT_NAME_TITLE, text, show_name, NULL);
    buttons[EOS_PANE_GPIO] = eos_ui_button(list, LV_SYMBOL_CHARGE, "GPIO", TXT_GPIO_SUMMARY, open_gpio, NULL);
#if CONFIG_EOS_UPDATE
    buttons[EOS_PANE_UPDATE] = eos_ui_button(list, LV_SYMBOL_DOWNLOAD, TXT_UPDATE, eos_version(), open_update, NULL);
#endif
    buttons[EOS_PANE_ABOUT] = eos_ui_button(list, LV_SYMBOL_LIST, TXT_ABOUT_TITLE, TXT_ABOUT_HINT, show_info, NULL);
    if (eos_touch_can_calibrate()) eos_ui_button(list, LV_SYMBOL_GPS, TXT_CALIBRATE, NULL, calibrate, NULL);
    if (eos_board_has_power_off()) eos_ui_button(list, LV_SYMBOL_POWER, TXT_POWER_OFF, NULL, power_off, NULL);
    if (current && buttons[current]) highlight(buttons[current]);
}

void eos_ui_settings_list_refresh(void)
{
    char text[64];
    eos_ui_wifi_summary(text, sizeof(text));
    if (strcmp(lv_label_get_text(lv_obj_get_child(s_network, 2)), text) != 0) eos_ui_button_set_detail(s_network, text);
}

static void build_settings(lv_obj_t *content) { eos_ui_settings_list(content, EOS_PANE_NONE); }

void eos_ui_settings(void)
{
    static const eos_screen_t screen = { .title = TXT_SETTINGS, .build = build_settings, .back = eos_ui_home };
    if (eos_ui_two_panes()) eos_ui_wifi();
    else eos_ui_show(&screen);
}

void eos_ui_leave_settings(void)
{
    if (eos_ui_two_panes()) eos_ui_home();
    else eos_ui_settings();
}
