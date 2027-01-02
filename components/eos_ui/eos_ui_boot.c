/*
 * The screen of the start: lit as soon as the storage is there, it says what is being started, as some of it takes
 * seconds.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_ui.h"
#include "eos.h"
#include "eos_display.h"

static lv_obj_t *s_screen, *s_lines, *s_last;
static const char *s_last_text;

static lv_obj_t *add_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_text(label, text);
    return label;
}

static void show_screen(void)
{
    s_screen = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_screen);
    lv_obj_set_size(s_screen, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(0x0d1522), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(s_screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_screen, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_screen, eos_ui_px(4), 0);
    lv_obj_set_scrollable(s_screen, false);
    add_label(s_screen, "EspOS", eos_ui_layout()->big, 0xffffff);
    add_label(s_screen, EOS_VERSION, eos_ui_layout()->text, 0x7c8aa5);
    s_lines = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_lines);
    lv_obj_set_size(s_lines, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_lines, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_lines, eos_ui_px(2), 0);
    lv_obj_set_style_pad_top(s_lines, eos_ui_px(14), 0);
}

void eos_ui_boot(eos_boot_step_t step)
{
    static const char *const names[] = { TXT_BOOT_APPS, TXT_BOOT_WIFI, TXT_BOOT_SERVICES, TXT_BOOT_INTERFACE };
    if (eos_display_start() != ESP_OK) return;
    eos_display_lock();
    if (!s_screen) show_screen();
    if (s_last) {
        lv_label_set_text_fmt(s_last, LV_SYMBOL_OK "  %s", s_last_text);
        lv_obj_set_style_text_color(s_last, lv_color_hex(0x7c8aa5), 0);
    }
    s_last_text = names[step];
    s_last = add_label(s_lines, "", eos_ui_layout()->text, 0xffffff);
    lv_label_set_text_fmt(s_last, "     %s...", s_last_text);
    eos_display_unlock();
}

void eos_ui_boot_end(void)
{
    if (!s_screen) return;
    eos_display_lock();
    lv_obj_delete(s_screen);
    s_screen = s_lines = s_last = NULL;
    eos_display_unlock();
}
