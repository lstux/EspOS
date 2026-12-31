/* Bluetooth keyboards, mice and gamepads: the saved ones, the search and the pairing */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_bt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAX_FOUND 8

typedef enum { SCAN_IDLE, SCAN_RUNNING, SCAN_DONE, SCAN_FAILED } scan_state_t;

static volatile scan_state_t s_scan;
static eos_bt_device_t *s_found;
static size_t s_found_count;
static eos_bt_device_t s_chosen;
static uint32_t s_shown;                /* what the screen was built for, see summary() */

static const eos_screen_t s_screen;

bool eos_ui_bluetooth_summary(char *out, size_t size)
{
    eos_bt_status_t bt;
    eos_bt_status(&bt);
    if (!bt.supported) return false;
    if (bt.connected) snprintf(out, size, bt.connected > 1 ? TXT_BT_MANY_CONNECTED : TXT_BT_ONE_CONNECTED, bt.connected);
    else snprintf(out, size, "%s", bt.running ? TXT_BT_NONE_CONNECTED : TXT_BT_OFF);
    return true;
}

static const char *kind_name(uint8_t kinds)
{
    if (kinds & EOS_BT_GAMEPAD) return TXT_GAMEPAD;
    if (kinds & EOS_BT_KEYBOARD) return TXT_KEYBOARD;
    return kinds & EOS_BT_MOUSE ? TXT_MOUSE : TXT_DEVICE;
}

/* Changes when the screen has to be built again */
static uint32_t summary(void)
{
    eos_bt_status_t bt;
    eos_bt_status(&bt);
    eos_bt_device_t saved[EOS_BT_MAX_SAVED];
    const size_t count = eos_bt_saved(saved);
    uint32_t out = s_scan | bt.connecting << 2 | bt.error << 3 | bt.enabled << 5 | (bt.passkey % 0xFFFF) << 16;
    for (size_t i = 0; i < count; i++) out += (saved[i].connected ? 3 : 1) << (6 + 2 * i);
    return out;
}

static void refresh(void)
{
    if (summary() != s_shown) eos_ui_show(&s_screen);
}

/* ---- One device ---- */

static void forget(lv_event_t *event)
{
    eos_bt_forget(&s_chosen.address);
    eos_ui_bluetooth();
}

static void build_device(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    char text[96];
    snprintf(text, sizeof(text), "%s\n%s", s_chosen.name[0] ? s_chosen.name : TXT_NO_NAME,
             s_chosen.connected ? TXT_BT_CONNECTED : TXT_BT_RECONNECTS);
    eos_ui_text(list, text);
    eos_ui_button(list, LV_SYMBOL_TRASH, TXT_BT_FORGET, NULL, forget, NULL);
}

static void show_device(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = "Bluetooth", .pane = EOS_PANE_BLUETOOTH, .build = build_device, .back = eos_ui_bluetooth };
    eos_bt_device_t saved[EOS_BT_MAX_SAVED];
    const size_t index = (uintptr_t)lv_event_get_user_data(event);
    if (index >= eos_bt_saved(saved)) return;
    s_chosen = saved[index];
    eos_ui_show(&screen);
}

/* ---- The list ---- */

static void scan_task(void *arg)
{
    s_found_count = MAX_FOUND;
    s_scan = eos_bt_scan(s_found, &s_found_count) == ESP_OK ? SCAN_DONE : SCAN_FAILED;
    vTaskDelete(NULL);
}

static void start_scan(lv_event_t *event)
{
    if (s_scan == SCAN_RUNNING) return;
    if (!s_found) s_found = malloc(MAX_FOUND * sizeof(*s_found));
    s_scan = SCAN_RUNNING;
    if (!s_found || xTaskCreate(scan_task, "bt_scan", 3072, NULL, 3, NULL) != pdPASS) s_scan = SCAN_FAILED;
    refresh();
}

static void connect(lv_event_t *event)
{
    const eos_bt_device_t device = s_found[(uintptr_t)lv_event_get_user_data(event)];
    if (eos_bt_connect(&device) != ESP_OK) return;
    s_chosen = device;
    s_scan = SCAN_IDLE;
    refresh();
}

static void change_layout(lv_event_t *event)
{
    eos_bt_set_layout(strcmp(eos_bt_layout(), "azerty") == 0 ? "qwerty" : "azerty");
    eos_ui_button_set_detail(lv_event_get_current_target(event), strcmp(eos_bt_layout(), "azerty") == 0 ? "AZERTY" : "QWERTY");
}

static void restart(lv_event_t *event)
{
    eos_bt_status_t bt;
    eos_bt_status(&bt);
    if (eos_bt_enable(!bt.running) == ESP_OK) esp_restart();
}

static void add_found(lv_obj_t *list)
{
    eos_bt_device_t saved[EOS_BT_MAX_SAVED];
    const size_t saved_count = eos_bt_saved(saved);
    if (saved_count == EOS_BT_MAX_SAVED) {
        eos_ui_text(list, TXT_BT_FULL);
        return;
    }
    for (size_t i = 0; i < s_found_count; i++) {
        char text[48];
        snprintf(text, sizeof(text), "%s, %d dBm", kind_name(s_found[i].kinds), s_found[i].rssi);
        lv_obj_t *button = eos_ui_button(list, LV_SYMBOL_PLUS, s_found[i].name[0] ? s_found[i].name : TXT_NO_NAME, text, connect, (void *)(uintptr_t)i);
        if (i == 0) lv_group_focus_obj(button);
    }
    if (s_found_count == 0) eos_ui_text(list, TXT_BT_NONE_FOUND);
}

static void build(lv_obj_t *content)
{
    static const char *const errors[] = {
        "", TXT_BT_ERR_NO_ANSWER, TXT_BT_ERR_PAIRING,
        TXT_BT_ERR_NOT_INPUT,
    };
    s_shown = summary();
    eos_bt_status_t bt;
    eos_bt_status(&bt);
    lv_obj_t *list = eos_ui_list(content);
    char text[96];
    if (!bt.running) {
        eos_ui_text(list, TXT_BT_USES_MEMORY);
        eos_ui_button(list, LV_SYMBOL_BLUETOOTH, TXT_BT_ENABLE, NULL, restart, NULL);
        return;
    }
    if (bt.connecting) {
        const char *name = s_chosen.name[0] ? s_chosen.name : TXT_BT_THE_DEVICE;
        if (bt.passkey) snprintf(text, sizeof(text), TXT_BT_TYPE_PASSKEY, (unsigned)bt.passkey, name);
        else snprintf(text, sizeof(text), TXT_BT_CONNECTING, name);
        eos_ui_text(list, text);
        return;
    }
    if (bt.error) eos_ui_text(list, errors[bt.error]);

    eos_bt_device_t saved[EOS_BT_MAX_SAVED];
    const size_t count = eos_bt_saved(saved);
    for (size_t i = 0; i < count; i++) {
        size_t len = snprintf(text, sizeof(text), "%s, %s", kind_name(saved[i].kinds), saved[i].connected ? TXT_BT_STATE_CONNECTED : TXT_BT_STATE_ABSENT);
        if (saved[i].battery >= 0) snprintf(text + len, sizeof(text) - len, TXT_BT_BATTERY, saved[i].battery);
        eos_ui_button(list, saved[i].connected ? LV_SYMBOL_OK : LV_SYMBOL_BLUETOOTH, saved[i].name[0] ? saved[i].name : TXT_NO_NAME, text, show_device, (void *)(uintptr_t)i);
    }
    eos_ui_button(list, LV_SYMBOL_REFRESH, s_scan == SCAN_RUNNING ? TXT_SEARCHING : TXT_BT_SEARCH_DEVICE, NULL, start_scan, NULL);
    if (s_scan == SCAN_DONE) add_found(list);
    if (s_scan == SCAN_FAILED) eos_ui_text(list, TXT_SCAN_FAILED);
    if (s_scan == SCAN_IDLE) {
        eos_ui_button(list, LV_SYMBOL_KEYBOARD, "Lettres du clavier", strcmp(eos_bt_layout(), "azerty") == 0 ? "AZERTY" : "QWERTY", change_layout, NULL);
        eos_ui_button(list, LV_SYMBOL_POWER, TXT_BT_DISABLE, NULL, restart, NULL);
    }
}

static void leave(void)
{
    if (s_scan != SCAN_RUNNING) s_scan = SCAN_IDLE;
    eos_ui_leave_settings();
}

static const eos_screen_t s_screen = { .title = "Bluetooth", .pane = EOS_PANE_BLUETOOTH, .build = build, .refresh = refresh, .back = leave };

void eos_ui_bluetooth(void) { eos_ui_show(&s_screen); }
