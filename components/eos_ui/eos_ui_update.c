/*
 * The settings' update screen (eos_update.h): what runs, what is published, and a button to install it. The network
 * and the flash are worked by a task of their own; the board restarts once the new version is written.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_update.h"

#include <stdio.h>
#include <string.h>
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static eos_update_t s_update;
static esp_err_t s_error;
static volatile bool s_busy;
static volatile int s_percent = -1;     /* -1: checking, not installing */
static bool s_pending;
static lv_timer_t *s_watch;
static lv_obj_t *s_progress;            /* only while it is shown */

static void build(lv_obj_t *content);
static void leave(void) { s_progress = NULL; }
static const eos_screen_t s_screen = { .title = TXT_UPDATE, .pane = EOS_PANE_UPDATE, .build = build, .back = eos_ui_leave_settings, .leave = leave };

static void advance(int percent, void *context) { s_percent = percent; }

static void check(void *arg)
{
    s_error = eos_update_check(&s_update);
    s_busy = false;
    vTaskDelete(NULL);
}

static void install(void *arg)
{
    s_error = eos_update_install(&s_update, advance, NULL);
    if (s_error == ESP_OK) {
        s_percent = 100;
        vTaskDelay(pdMS_TO_TICKS(1500));        /* time to say that it restarts */
        esp_restart();
    }
    s_percent = -1;
    s_busy = false;
    vTaskDelete(NULL);
}

static void start(TaskFunction_t work)
{
    if (s_busy) return;
    s_busy = s_pending = true;
    s_error = ESP_OK;
    /* The task writes the flash: its stack has to be in the internal RAM, as xTaskCreate() gives */
    if (xTaskCreate(work, "update", 8192, NULL, 4, NULL) != pdPASS) {
        s_busy = false;
        s_error = ESP_ERR_NO_MEM;
    }
}

static void watch(lv_timer_t *timer)
{
    if (s_progress && s_percent >= 0) {
        char text[96];
        if (s_percent >= 100) snprintf(text, sizeof(text), "%s", TXT_UPDATE_RESTARTING);
        else snprintf(text, sizeof(text), TXT_UPDATE_RECEIVING, s_percent);
        lv_label_set_text(s_progress, text);
    }
    if (!s_pending || s_busy) return;
    s_pending = false;
    if (eos_ui_current() == &s_screen) eos_ui_show(&s_screen);
}

static void install_clicked(lv_event_t *event)
{
    s_percent = 0;
    start(install);
    eos_ui_show(&s_screen);
}

static void check_clicked(lv_event_t *event)
{
    start(check);
    eos_ui_show(&s_screen);
}

static void build(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    char text[160];
    snprintf(text, sizeof(text), TXT_UPDATE_RUNNING, eos_version());
    eos_ui_text(list, text);
    if (!eos_update_supported()) {
        eos_ui_text(list, TXT_UPDATE_USB);
        return;
    }
    if (s_busy) {
        lv_obj_t *label = eos_ui_text(list, TXT_UPDATE_CHECKING);
        if (s_percent >= 0) s_progress = label;
        return;
    }
    if (s_error != ESP_OK) {
        eos_ui_text(list, s_error == ESP_ERR_NOT_FOUND ? TXT_UPDATE_NONE : s_error == ESP_ERR_INVALID_CRC ? TXT_UPDATE_DAMAGED : TXT_UPDATE_FAILED);
    } else if (s_update.version[0]) {
        /* The commit after "+" says little */
        snprintf(text, sizeof(text), s_update.newer ? TXT_UPDATE_NEWER : TXT_UPDATE_LATEST, (int)strcspn(s_update.version, "+"), s_update.version);
        eos_ui_text(list, text);
        if (s_update.newer) eos_ui_button(list, LV_SYMBOL_DOWNLOAD, TXT_UPDATE_INSTALL, TXT_UPDATE_KEEP, install_clicked, NULL);
    }
    eos_ui_button(list, LV_SYMBOL_REFRESH, TXT_UPDATE_CHECK, NULL, check_clicked, NULL);
}

void eos_ui_update(void)
{
    if (!s_watch) s_watch = lv_timer_create(watch, 200, NULL);
    if (!s_busy) {
        memset(&s_update, 0, sizeof(s_update));
        s_percent = -1;
        if (eos_update_supported()) start(check);
    }
    eos_ui_show(&s_screen);
}
