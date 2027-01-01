/*
 * An app that builds its screen with LVGL (eos_lv.h), on the boards with a large display: a button that counts.
 * Esc, B or "Quit" to leave.
 */
#include "eos_app.h"
#include "eos_input.h"
#include "eos_lv.h"

static volatile bool s_quit;
static int s_count;

static void counted(lv_event_t *event) { lv_label_set_text_fmt(lv_event_get_user_data(event), "%d", ++s_count); }
static void quit(lv_event_t *event) { s_quit = true; }

static lv_obj_t *button(lv_obj_t *screen, const char *text, int y, lv_event_cb_t clicked, void *data)
{
    lv_obj_t *b = lv_button_create(screen);
    lv_obj_align(b, LV_ALIGN_CENTER, 0, y);
    lv_obj_add_event_cb(b, clicked, LV_EVENT_CLICKED, data);
    lv_label_set_text(lv_label_create(b), text);
    return b;
}

static int lvgl_main(int argc, char **argv)
{
    lv_obj_t *screen = eos_lv_begin();
    if (!screen) {
        printf("lvgl: this board cannot lend LVGL to apps\n");
        return 1;
    }
    s_quit = false;
    s_count = 0;
    eos_display_lock();
    lv_obj_t *count = lv_label_create(screen);
    lv_label_set_text(count, "0");
    lv_obj_align(count, LV_ALIGN_CENTER, 0, -80);
    button(screen, "Count", 0, counted, count);
    button(screen, "Quit", 80, quit, NULL);
    eos_display_unlock();
    while (!s_quit) {
        eos_key_t key;
        if (eos_key_read(&key, 100) && key == EOS_KEY_BACK) break;
    }
    eos_lv_end();
    return 0;
}

EOS_APP(lvgl_main)
