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

typedef enum { EOS_LV_TEXT, EOS_LV_BIG, EOS_LV_CLOCK } eos_lv_font_t;
/** The fonts of the system: text with accents and symbols, a big one without accents, and the large figures of
 * the clock (figures, "-", ":" and "°") */
const lv_font_t *eos_lv_font(eos_lv_font_t font);

/**
 * The system's on-screen keyboard (AZERTY), typing into @a field, at the bottom of the screen. It sends
 * LV_EVENT_READY when its OK key is touched; the app deletes it. The screen's font has to be eos_lv_font()'s, for
 * its symbols. @return NULL when there is none
 */
lv_obj_t *eos_lv_keyboard(lv_obj_t *field);
/** For the system: what makes that keyboard */
void eos_lv_set_keyboard(lv_obj_t *(*make)(lv_obj_t *field));

/** @return an empty screen, shown, or NULL */
lv_obj_t *eos_lv_begin(void);
/** Deletes it and shows what was there before. Done by the system if the app forgets to. */
void eos_lv_end(void);

#ifdef __cplusplus
}
#endif
