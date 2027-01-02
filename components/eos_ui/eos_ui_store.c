/*
 * The store's screen: the apps of the catalog (eos_store.h), installed or updated by a touch; one that is installed
 * is then opened or removed. The network and the files are worked by a task of their own.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

typedef enum { JOB_LIST, JOB_INSTALL, JOB_REMOVE } job_t;

/* Shared with the task: it owns them until it clears s_busy */
static eos_store_app_t *s_apps;
static eos_store_state_t s_states[EOS_STORE_MOST];
static char s_paths[EOS_STORE_MOST][EOS_PATH_MAX];
static int s_count, s_chosen;
static job_t s_job;
static esp_err_t s_list_error, s_job_error;
static volatile bool s_busy;
static bool s_pending, s_listed;
static lv_timer_t *s_watch;

static void show(void);

static void work(void *arg)
{
    if (s_job == JOB_LIST) {
        s_list_error = eos_store_list(s_apps, &s_count);
    } else if (s_job == JOB_INSTALL) {
        s_job_error = eos_store_install(&s_apps[s_chosen]);
    } else {
        s_job_error = eos_store_remove(&s_apps[s_chosen]);
    }
    for (int i = 0; i < s_count; i++) s_states[i] = eos_store_state(&s_apps[i], s_paths[i]);
    s_busy = false;
    vTaskDelete(NULL);
}

static void start(job_t job)
{
    if (s_busy || !s_apps) return;
    s_job = job;
    s_job_error = ESP_OK;
    s_busy = s_pending = true;
    if (xTaskCreate(work, "store", 8192, NULL, 4, NULL) != pdPASS) {
        s_busy = false;
        s_job_error = s_list_error = ESP_ERR_NO_MEM;
    }
}

static const eos_screen_t s_screen, s_app_screen;

static void watch(lv_timer_t *timer)
{
    if (!s_pending || s_busy) return;
    s_pending = false;
    s_listed = true;
    if (eos_ui_current() == &s_screen) show();
    else if (eos_ui_current() == &s_app_screen) {
        if (s_job == JOB_REMOVE && s_job_error == ESP_OK) show();
        else eos_ui_show(&s_app_screen);
    }
}

static const char *reason(esp_err_t err)
{
    if (err == ESP_ERR_NOT_FOUND) return TXT_STORE_NONE;
    if (err == ESP_ERR_NOT_SUPPORTED) return TXT_STORE_OLD_SYSTEM;
    if (err == ESP_ERR_INVALID_CRC) return TXT_STORE_DAMAGED;
    return TXT_STORE_FAILED;
}

/* ---- One app ---- */

static void install(lv_event_t *event)
{
    start(JOB_INSTALL);
    eos_ui_show(&s_app_screen);
}

static void remove_app(lv_event_t *event)
{
    start(JOB_REMOVE);
    eos_ui_show(&s_app_screen);
}

static void open_app(lv_event_t *event) { eos_ui_run_app(s_paths[s_chosen]); }

static void build_app(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    const eos_store_app_t *app = &s_apps[s_chosen];
    eos_ui_text(list, app->name);
    eos_ui_text(list, app->about);
    char text[96];
    snprintf(text, sizeof(text), TXT_KB, (unsigned)((app->size + 1023) / 1024));
    eos_ui_text(list, text);
    if (s_busy) {
        eos_ui_text(list, s_job == JOB_REMOVE ? TXT_STORE_REMOVING : TXT_STORE_INSTALLING);
        return;
    }
    if (s_job_error != ESP_OK) eos_ui_text(list, reason(s_job_error));
    const eos_store_state_t state = s_states[s_chosen];
    if (state != EOS_STORE_INSTALLED) {
        eos_ui_button(list, LV_SYMBOL_DOWNLOAD, state == EOS_STORE_ABSENT ? TXT_STORE_INSTALL : TXT_STORE_UPDATE, NULL, install, NULL);
    }
    if (state != EOS_STORE_ABSENT) {
        eos_ui_button(list, LV_SYMBOL_PLAY, TXT_STORE_OPEN, NULL, open_app, NULL);
        eos_ui_button(list, LV_SYMBOL_TRASH, TXT_STORE_REMOVE, NULL, remove_app, NULL);
    }
}

static void app_chosen(lv_event_t *event)
{
    if (s_busy) return;
    s_chosen = (intptr_t)lv_event_get_user_data(event);
    s_job_error = ESP_OK;
    eos_ui_show(&s_app_screen);
}

/* ---- The catalog ---- */

static void again(lv_event_t *event)
{
    s_listed = false;
    start(JOB_LIST);
    show();
}

static void build(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    if (!s_listed) {
        eos_ui_text(list, TXT_STORE_LOADING);
        return;
    }
    if (s_list_error != ESP_OK) {
        eos_ui_text(list, reason(s_list_error));
        eos_ui_button(list, LV_SYMBOL_REFRESH, TXT_STORE_AGAIN, NULL, again, NULL);
        return;
    }
    if (!s_count) eos_ui_text(list, TXT_STORE_NONE);
    for (int i = 0; i < s_count; i++) {
        static const char *const icons[] = { LV_SYMBOL_DOWNLOAD, LV_SYMBOL_OK, LV_SYMBOL_REFRESH };
        eos_ui_button(list, icons[s_states[i]], s_apps[i].name, s_apps[i].about, app_chosen, (void *)(intptr_t)i);
    }
}

static const eos_screen_t s_screen = { .title = TXT_STORE, .build = build, .back = eos_ui_home };
static const eos_screen_t s_app_screen = { .title = TXT_STORE, .build = build_app, .back = show };

static void show(void) { eos_ui_show(&s_screen); }

void eos_ui_store(void)
{
    if (!s_apps) s_apps = malloc(EOS_STORE_MOST * sizeof(*s_apps));
    if (!s_watch) s_watch = lv_timer_create(watch, 200, NULL);
    if (!s_busy) {
        s_listed = false;
        start(JOB_LIST);
    }
    show();
}
