/* The calculator. The calculation is in eos_calc.c. */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_calc.h"

#include <stdio.h>
#include <string.h>

#define TIMES "\xC3\x97"
#define DIVIDED "\xC3\xB7"

static eos_calc_t s_calc;
static char s_before[EOS_CALC_MAX + 1];     /* what gave the result */
static bool s_failed;                       /* "=" had no result */
static lv_obj_t *s_text, *s_small, *s_keys; /* only used while the screen is shown. s_small can be NULL. */
static lv_font_t s_key_font;

static const char *const s_wide[] = {
    "7", "8", "9", LV_SYMBOL_BACKSPACE, "C", "\n",
    "4", "5", "6", TIMES, DIVIDED, "\n",
    "1", "2", "3", "+", "-", "\n",
    "0", TXT_DECIMAL_POINT, "( )", "%", "=", "",
};
static const char *const s_upright[] = {
    "C", "( )", "%", DIVIDED, "\n",
    "7", "8", "9", TIMES, "\n",
    "4", "5", "6", "-", "\n",
    "1", "2", "3", "+", "\n",
    "0", TXT_DECIMAL_POINT, LV_SYMBOL_BACKSPACE, "=", "",
};

/* As it is written for people. @param out 2 bytes for each character, and one more */
static void write_text(const char *text, char *out)
{
    for (; *text; text++) {
        const char *shown = *text == '*' ? TIMES : *text == '/' ? DIVIDED : *text == '.' ? TXT_DECIMAL_POINT : NULL;
        if (shown) out = stpcpy(out, shown);
        else *out++ = *text;
    }
    *out = '\0';
}

static void show(void)
{
    char text[2 * EOS_CALC_MAX + 8], result[32];
    write_text(s_calc.text, text);
    lv_label_set_text(s_text, *text ? text : "0");
    if (!s_small) {
        if (s_failed) lv_label_set_text(s_text, TXT_CALC_ERROR);
        return;
    }
    double value;
    *text = '\0';
    if (s_failed) {
        strlcpy(text, TXT_CALC_ERROR, sizeof(text));
    } else if (s_calc.done) {
        write_text(s_before, text);
        strlcat(text, " =", sizeof(text));
    } else if (strpbrk(s_calc.text, "+-*/%(") && eos_calc_evaluate(s_calc.text, &value) == EOS_CALC_OK) {
        eos_calc_format(value, result, sizeof(result));
        strcpy(text, "= ");
        write_text(result, text + 2);
    }
    lv_label_set_text(s_small, text);
}

/* @param key a character of eos_calc_type(), '=', 'C' or EOS_KEY_BACKSPACE */
static void press(char key)
{
    s_failed = false;
    if (key == '=') {
        char before[sizeof(s_before)];
        strlcpy(before, s_calc.text, sizeof(before));
        if (!s_calc.done) {
            s_failed = eos_calc_equals(&s_calc) == EOS_CALC_ERROR;
            if (s_calc.done) strlcpy(s_before, before, sizeof(s_before));
        }
    } else if (key == 'C') {
        eos_calc_clear(&s_calc);
    } else if (key == EOS_KEY_BACKSPACE) {
        eos_calc_delete(&s_calc);
    } else {
        eos_calc_type(&s_calc, key);
    }
    show();
}

static void pressed(lv_event_t *event)
{
    const uint32_t index = lv_buttonmatrix_get_selected_button(s_keys);
    const char *text = index == LV_BUTTONMATRIX_BUTTON_NONE ? NULL : lv_buttonmatrix_get_button_text(s_keys, index);
    if (!text) return;
    if (strcmp(text, TIMES) == 0) press('*');
    else if (strcmp(text, DIVIDED) == 0) press('/');
    else if (strcmp(text, TXT_DECIMAL_POINT) == 0) press('.');
    else if (strcmp(text, "( )") == 0) press('b');
    else if (strcmp(text, LV_SYMBOL_BACKSPACE) == 0) press(EOS_KEY_BACKSPACE);
    else press(text[0]);
}

/* A finger needs no selected key */
static void touched(lv_event_t *event)
{
    if (eos_ui_touching()) lv_obj_remove_state(s_keys, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
}

static bool select_key(uint32_t lvgl_key)
{
    if (lv_obj_has_state(s_keys, LV_STATE_FOCUS_KEY)) {
        lv_obj_send_event(s_keys, LV_EVENT_KEY, &lvgl_key);
    } else {
        lv_buttonmatrix_set_selected_button(s_keys, 0);
        lv_obj_add_state(s_keys, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
    }
    return true;
}

static bool on_key(eos_key_t key)
{
    if (eos_key_is_char(key)) {
        if (key == ',') key = '.';
        if (key == 'x' || key == 'X') key = '*';
        if (key == 'c' || key == 'a' || key == 'A') key = 'C';      /* the calculator face has AC */
        if (key < 0x80 && strchr("0123456789.+-*/%()=C", key)) press(key);
        return true;
    }
    switch (key) {
        case EOS_KEY_ENTER: press('='); return true;
        case EOS_KEY_DELETE: press('C'); return true;
        case EOS_KEY_BACKSPACE:
            if (!s_calc.text[0]) return false;
            press(EOS_KEY_BACKSPACE);
            return true;
        case EOS_KEY_PREV: case EOS_KEY_LEFT: return select_key(LV_KEY_LEFT);
        case EOS_KEY_NEXT: case EOS_KEY_RIGHT: return select_key(LV_KEY_RIGHT);
        case EOS_KEY_UP: return select_key(LV_KEY_UP);
        case EOS_KEY_DOWN: return select_key(LV_KEY_DOWN);
        case EOS_KEY_OK:
            if (lv_obj_has_state(s_keys, LV_STATE_FOCUS_KEY)) pressed(NULL);
            else select_key(0);
            return true;
        default: return false;
    }
}

static lv_obj_t *add_label(lv_obj_t *display, const lv_font_t *font, lv_align_t align)
{
    /* Without a width: the start of a long text goes out on the left, and its end stays in sight */
    lv_obj_t *label = lv_label_create(display);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_align(label, align, 0, 0);
    return label;
}

static void build(lv_obj_t *content)
{
    const eos_ui_layout_t *layout = eos_ui_layout();
    const bool small = layout->level == EOS_UI_SMALL, upright = eos_ui_width() < eos_ui_height();
    const lv_font_t *font = small ? layout->text : layout->big;
    const int height = lv_obj_get_style_height(content, 0), margin = small ? 2 : eos_ui_px(6);
    const int display_height = lv_font_get_line_height(font) + (small ? 0 : lv_font_get_line_height(layout->text));

    lv_obj_t *display = lv_obj_create(content);
    lv_obj_remove_style_all(display);
    lv_obj_set_size(display, eos_ui_width() - 2 * eos_ui_px(14), display_height);
    lv_obj_set_x(display, eos_ui_px(14));
    s_small = small ? NULL : add_label(display, layout->text, LV_ALIGN_TOP_RIGHT);
    if (s_small) lv_obj_set_style_text_color(s_small, EOS_COLOR_MUTED, 0);
    s_text = add_label(display, font, LV_ALIGN_BOTTOM_RIGHT);

    s_keys = lv_buttonmatrix_create(content);
    lv_group_remove_obj(s_keys);            /* on_key() moves the selection */
    lv_buttonmatrix_set_map(s_keys, upright ? s_upright : s_wide);
    lv_buttonmatrix_set_button_ctrl_all(s_keys, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
    for (uint32_t i = 0; i < 20; i++) {
        const char *text = lv_buttonmatrix_get_button_text(s_keys, i);
        if ((text[0] < '0' || text[0] > '9') && strcmp(text, TXT_DECIMAL_POINT) != 0) lv_buttonmatrix_set_button_ctrl(s_keys, i, LV_BUTTONMATRIX_CTRL_CHECKED);
    }
    lv_obj_set_size(s_keys, lv_pct(100), height - display_height - margin);
    lv_obj_align(s_keys, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_radius(s_keys, 0, 0);
    lv_obj_set_style_border_width(s_keys, 0, 0);
    lv_obj_set_style_bg_opa(s_keys, LV_OPA_TRANSP, 0);
    lv_obj_set_style_outline_width(s_keys, 0, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_pad_all(s_keys, margin, 0);
    lv_obj_set_style_pad_gap(s_keys, small ? 1 : eos_ui_px(4), 0);
    s_key_font = layout->level >= EOS_UI_LARGE ? eos_font_big : *layout->text;
    if (layout->level >= EOS_UI_LARGE) s_key_font.fallback = layout->text;      /* for the arrow */
    lv_obj_set_style_text_font(s_keys, &s_key_font, LV_PART_ITEMS);
    lv_obj_set_style_outline_color(s_keys, EOS_COLOR_TEXT, LV_PART_ITEMS | LV_STATE_FOCUS_KEY);     /* seen on every key */
    lv_obj_add_event_cb(s_keys, touched, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_keys, pressed, LV_EVENT_VALUE_CHANGED, NULL);
    if (!eos_ui_touching()) select_key(0);
    if (!eos_ui_touch()) eos_ui_navigation(false);      /* holding left or right moves along the keys */
    show();
}

static void leave(void)
{
    if (!eos_ui_touch()) eos_ui_navigation(true);
}

void eos_ui_calc(void)
{
    static const eos_screen_t screen = { .build = build, .key = on_key, .back = eos_ui_home, .leave = leave };
    eos_ui_show(&screen);
}
