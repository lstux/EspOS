#include "eos_lv.h"
#include "eos_input.h"
#include "eos_fonts.h"

static lv_obj_t *s_screen, *s_before;

lv_obj_t *eos_lv_begin(void)
{
    if (s_screen) return s_screen;
    if (eos_display_start() != ESP_OK) return NULL;
    eos_display_lock();
    s_before = lv_screen_active();
    s_screen = lv_obj_create(NULL);
    if (s_screen) lv_screen_load(s_screen);
    eos_display_unlock();
    if (s_screen) {
        eos_touch_keep_pointer(true);       /* the keys are the app's, the touch screen stays LVGL's */
        eos_key_grab(true);
    }
    return s_screen;
}

void eos_lv_end(void)
{
    if (!s_screen) return;
    eos_display_lock();
    lv_screen_load(s_before);
    lv_obj_delete(s_screen);        /* with it, the callbacks that lead into the app */
    s_screen = NULL;
    eos_display_unlock();
    eos_key_grab(false);
    eos_touch_keep_pointer(false);
}

const lv_font_t *eos_lv_font(eos_lv_font_t font)
{
    return font == EOS_LV_BIG ? &eos_font_big_huge : font == EOS_LV_CLOCK ? &eos_font_clock_huge : &eos_font_text_huge;
}

static lv_obj_t *(*s_keyboard)(lv_obj_t *field);

void eos_lv_set_keyboard(lv_obj_t *(*make)(lv_obj_t *field)) { s_keyboard = make; }

lv_obj_t *eos_lv_keyboard(lv_obj_t *field) { return s_keyboard ? s_keyboard(field) : NULL; }
