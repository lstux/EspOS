/*
 * For apps that build their screen with LVGL, on the boards with a large display.
 *
 *     lv_obj_t *screen = eos_lv_begin();           // NULL: no LVGL for apps here
 *     eos_display_lock();
 *     lv_label_set_text(lv_label_create(screen), "Bonjour");
 *     eos_display_unlock();
 *     eos_key_t key;
 *     while (!eos_key_read(&key, 100) || key != EOS_KEY_BACK) { ... }
 *     eos_lv_end();
 *
 * The system goes on drawing and reading the touch screen: event and timer callbacks run in its display task, with
 * little stack, and every lv_* call made outside them needs eos_display_lock(). The keys are the app's.
 */
#pragma once

#include "eos_display.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { EOS_LV_TEXT, EOS_LV_BIG } eos_lv_font_t;
/** The fonts of the system: text with accents and symbols, and a big one without accents */
const lv_font_t *eos_lv_font(eos_lv_font_t font);

/** @return an empty screen, shown, or NULL */
lv_obj_t *eos_lv_begin(void);
/** Deletes it and shows what was there before. Done by the system if the app forgets to. */
void eos_lv_end(void);

#ifdef __cplusplus
}
#endif
