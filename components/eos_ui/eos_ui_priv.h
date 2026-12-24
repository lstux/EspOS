#pragma once
#include "eos_input.h"
#include "lvgl.h"

LV_FONT_DECLARE(eos_font_text)
LV_FONT_DECLARE(eos_font_mono)

#define EOS_COLOR_BACKGROUND lv_color_hex(0x101514)
#define EOS_COLOR_BAR lv_color_hex(0x1C2523)
#define EOS_COLOR_TEXT lv_color_hex(0xE6ECEA)
#define EOS_COLOR_MUTED lv_color_hex(0x93A19D)
#define EOS_COLOR_ACCENT lv_color_hex(0x2BB08A)

typedef struct {
    const char *title;
    /** What the three front buttons do */
    const char *hints[3];
    void (*build)(lv_obj_t *content);
    /** Called every second while the screen is shown. Can be NULL. */
    void (*refresh)(void);
    /** Gets the keys instead of LVGL. @return false to leave the key to the interface. Can be NULL. */
    bool (*key)(eos_key_t key);
    void (*back)(void);
} eos_screen_t;

/** Replaces the content of the display. LVGL callbacks can call it on their own screen. */
void eos_ui_show(const eos_screen_t *screen);
void eos_ui_home(void);

/** A one-line text field. When it has the focus, OK opens the on-screen keyboard. */
lv_obj_t *eos_ui_text_field(lv_obj_t *parent, const char *placeholder, void (*submit)(const char *text));
/** Handles a key for the text field that has the focus. @return false when there is none, or the key isn't for it */
bool eos_ui_text_field_key(eos_key_t key);
