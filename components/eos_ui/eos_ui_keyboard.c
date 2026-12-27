/* Text entry, with the keyboard face or with an on-screen AZERTY keyboard and the front buttons or a finger. */
#include "eos_ui_priv.h"

#include <string.h>

static lv_obj_t *s_field;
static lv_obj_t *s_keyboard;
static void (*s_submit)(const char *text);
static bool s_lines;            /* the field has several lines: it is a text area of the caller */
static bool s_keyboard_touched; /* a finger opened the keyboard, so nothing is selected on it */

#define KEY(width) (LV_BUTTONMATRIX_CTRL_NO_REPEAT | (width))
#define SPECIAL(width) (LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CHECKED | (width))

#define LOWER(enter) {                                              \
    "a", "z", "e", "r", "t", "y", "u", "i", "o", "p", "\n",         \
    "q", "s", "d", "f", "g", "h", "j", "k", "l", "m", "\n",         \
    "ABC", "w", "x", "c", "v", "b", "n", LV_SYMBOL_BACKSPACE, "\n", \
    "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, enter, "",          \
}
#define UPPER(enter) {                                              \
    "A", "Z", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",         \
    "Q", "S", "D", "F", "G", "H", "J", "K", "L", "M", "\n",         \
    "abc", "W", "X", "C", "V", "B", "N", LV_SYMBOL_BACKSPACE, "\n", \
    "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, enter, "",          \
}
#define SYMBOLS(enter) {                                                     \
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",                  \
    "+", "-", "*", "/", "=", "%", "&", "@", "#", "$", "\n",                  \
    "!", "?", ".", ",", ":", ";", "'", "\"", "_", LV_SYMBOL_BACKSPACE, "\n", \
    "(", ")", "[", "]", "{", "}", "<", ">", "\\", "|", "\n",                 \
    "abc", LV_SYMBOL_LEFT, " ", "~", "^", "`", LV_SYMBOL_RIGHT, enter, "",   \
}
/* With the last key for a text of one line, then of several */
static const char *const s_lower[][38] = { LOWER(LV_SYMBOL_OK), LOWER(LV_SYMBOL_NEW_LINE) };
static const char *const s_upper[][38] = { UPPER(LV_SYMBOL_OK), UPPER(LV_SYMBOL_NEW_LINE) };
static const char *const s_symbols[][54] = { SYMBOLS(LV_SYMBOL_OK), SYMBOLS(LV_SYMBOL_NEW_LINE) };
static const lv_buttonmatrix_ctrl_t s_letters_ctrl[] = {
    KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
    KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
    SPECIAL(4), KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), SPECIAL(4),
    SPECIAL(4), SPECIAL(2), KEY(8), SPECIAL(2), SPECIAL(4),
};
static const lv_buttonmatrix_ctrl_t s_symbols_ctrl[] = {
    KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
    KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
    KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), SPECIAL(1),
    KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
    SPECIAL(4), SPECIAL(2), KEY(2), KEY(2), KEY(2), KEY(2), SPECIAL(2), SPECIAL(4),
};

static void close_keyboard(void)
{
    if (!s_keyboard) return;
    lv_obj_delete_async(s_keyboard);
    s_keyboard = NULL;
    lv_obj_set_style_pad_bottom(lv_obj_get_parent(s_field), 0, 0);
    eos_ui_navigation(true);
}

static void submit(void)
{
    close_keyboard();
    s_submit(lv_textarea_get_text(s_field));
}

static void keyboard_ready(lv_event_t *event) { submit(); }

/* A key of a keyboard without a text field. Before LVGL handles it, as it can change the letters. */
static void typed(lv_event_t *event)
{
    lv_obj_t *keyboard = lv_event_get_current_target(event);
    void (*type)(eos_key_t key) = lv_event_get_user_data(event);
    const uint32_t index = lv_buttonmatrix_get_selected_button(keyboard);
    const char *text = index == LV_BUTTONMATRIX_BUTTON_NONE ? NULL : lv_buttonmatrix_get_button_text(keyboard, index);
    if (text) {
        if (strcmp(text, LV_SYMBOL_BACKSPACE) == 0) type(EOS_KEY_BACKSPACE);
        else if (strcmp(text, LV_SYMBOL_LEFT) == 0) type(EOS_KEY_UP);         /* the shell's history */
        else if (strcmp(text, LV_SYMBOL_RIGHT) == 0) type(EOS_KEY_DOWN);
        else if (strcmp(text, LV_SYMBOL_OK) == 0) type(EOS_KEY_ENTER);
        else if (!text[1]) type((unsigned char)text[0]);
    }
    lv_keyboard_def_event_cb(event);
}

lv_obj_t *eos_ui_keyboard(lv_obj_t *parent, int bottom, lv_obj_t *field, void (*type)(eos_key_t key))
{
    lv_obj_t *keyboard = lv_keyboard_create(parent);
    lv_group_remove_obj(keyboard);          /* the physical keys go elsewhere */
    lv_obj_set_size(keyboard, lv_pct(100), eos_ui_layout()->keyboard_height);
    lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, -bottom);
    const int lines = field && !lv_textarea_get_one_line(field);
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER, s_lower[lines], s_letters_ctrl);
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_TEXT_UPPER, s_upper[lines], s_letters_ctrl);
    lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_SPECIAL, s_symbols[lines], s_symbols_ctrl);
    if (field) {
        lv_keyboard_set_textarea(keyboard, field);
    } else {
        lv_obj_remove_event_cb(keyboard, lv_keyboard_def_event_cb);
        lv_obj_add_event_cb(keyboard, typed, LV_EVENT_VALUE_CHANGED, type);
    }
    if (eos_ui_layout()->level == EOS_UI_SMALL) {
        lv_obj_set_style_pad_all(keyboard, 2, 0);
        lv_obj_set_style_pad_gap(keyboard, 1, 0);
        lv_obj_set_style_text_letter_space(keyboard, -1, LV_PART_ITEMS);
    }
    return keyboard;
}

static void open_keyboard(void)
{
    s_keyboard = eos_ui_keyboard(lv_screen_active(), eos_ui_layout()->navigation_height, s_field, NULL);
    s_keyboard_touched = eos_ui_touching();
    if (!s_keyboard_touched) {
        lv_buttonmatrix_set_selected_button(s_keyboard, 0);
        lv_obj_add_state(s_keyboard, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
    }
    lv_obj_add_event_cb(s_keyboard, keyboard_ready, LV_EVENT_READY, NULL);

    /* Keeps the field in sight, just above the keyboard. An area gets smaller, a line is scrolled. */
    lv_obj_t *list = lv_obj_get_parent(s_field);
    lv_obj_set_style_pad_bottom(list, eos_ui_layout()->keyboard_height, 0);
    lv_obj_update_layout(lv_screen_active());
    lv_area_t field, keyboard;
    lv_obj_get_coords(s_field, &field);
    lv_obj_get_coords(s_keyboard, &keyboard);
    if (!s_lines && field.y2 + 3 > keyboard.y1) lv_obj_scroll_by(list, 0, keyboard.y1 - field.y2 - 3, LV_ANIM_OFF);

    eos_ui_navigation(false);       /* holding left or right moves along the keyboard */
}

static void field_touched(lv_event_t *event)
{
    if (!s_keyboard) open_keyboard();
}

static void keyboard_key(uint32_t key)
{
    lv_obj_send_event(s_keyboard, LV_EVENT_KEY, &key);
}

static bool on_keyboard(eos_key_t key)
{
    switch (key) {
        case EOS_KEY_PREV: case EOS_KEY_LEFT: keyboard_key(LV_KEY_LEFT); return true;
        case EOS_KEY_NEXT: case EOS_KEY_RIGHT: keyboard_key(LV_KEY_RIGHT); return true;
        case EOS_KEY_UP: keyboard_key(LV_KEY_UP); return true;
        case EOS_KEY_DOWN: keyboard_key(LV_KEY_DOWN); return true;
        case EOS_KEY_OK:
            /* What LVGL does for a press on the selected button */
            lv_obj_send_event(s_keyboard, LV_EVENT_VALUE_CHANGED, NULL);
            return true;
        case EOS_KEY_BACK: case EOS_KEY_ESC: close_keyboard(); return true;
        default: return false;
    }
}

/* The position, in characters, of the start or the end of the line of the cursor */
static uint32_t line_edge(bool end)
{
    const uint32_t cursor = lv_textarea_get_cursor_pos(s_field);
    uint32_t position = 0, start = 0;
    for (const char *c = lv_textarea_get_text(s_field);; c++) {
        if ((*c & 0xC0) == 0x80) continue;      /* the rest of a UTF-8 character */
        if (!*c || (position >= cursor && (!end || *c == '\n'))) return end ? position : start;
        position++;
        if (*c == '\n') start = position;
    }
}

/* The keys that only make sense with several lines */
static bool move_in_lines(eos_key_t key)
{
    const int page = lv_obj_get_content_height(s_field) / lv_font_get_line_height(lv_obj_get_style_text_font(s_field, 0)) - 1;
    switch (key) {
        case EOS_KEY_UP: case EOS_KEY_PREV: lv_textarea_cursor_up(s_field); return true;
        case EOS_KEY_DOWN: case EOS_KEY_NEXT: lv_textarea_cursor_down(s_field); return true;
        case EOS_KEY_PAGE_UP: for (int i = 0; i < page; i++) lv_textarea_cursor_up(s_field); return true;
        case EOS_KEY_PAGE_DOWN: for (int i = 0; i < page; i++) lv_textarea_cursor_down(s_field); return true;
        case EOS_KEY_ENTER: lv_textarea_add_text(s_field, "\n"); return true;
        case EOS_KEY_TAB: lv_textarea_add_text(s_field, "\t"); return true;
        default: return false;
    }
}

bool eos_ui_text_field_key(eos_key_t key)
{
    if (!s_field) return false;
    /* With a finger on the screen's keyboard, the arrows of another one move in the text */
    const bool in_text = s_lines && s_keyboard_touched && key >= EOS_KEY_UP && key <= EOS_KEY_RIGHT;
    if (s_keyboard && !in_text && on_keyboard(key)) return true;
    if (!lv_obj_has_state(s_field, LV_STATE_FOCUSED)) return false;
    if (eos_key_is_char(key)) {
        char text[3] = { key };
        if (key >= 0x80) {
            text[0] = 0xC0 | key >> 6;
            text[1] = 0x80 | (key & 0x3F);
        }
        lv_textarea_add_text(s_field, text);
        return true;
    }
    if (s_lines && move_in_lines(key)) return true;
    switch (key) {
        case EOS_KEY_BACKSPACE: lv_textarea_delete_char(s_field); return true;
        case EOS_KEY_DELETE: lv_textarea_delete_char_forward(s_field); return true;
        case EOS_KEY_LEFT: lv_textarea_cursor_left(s_field); return true;
        case EOS_KEY_RIGHT: lv_textarea_cursor_right(s_field); return true;
        case EOS_KEY_HOME: lv_textarea_set_cursor_pos(s_field, line_edge(false)); return true;
        case EOS_KEY_END: lv_textarea_set_cursor_pos(s_field, line_edge(true)); return true;
        case EOS_KEY_ENTER: submit(); return true;
        case EOS_KEY_OK: open_keyboard(); return true;
        default: return false;
    }
}

void eos_ui_text_field_leave(void)
{
    close_keyboard();
    s_field = NULL;
}

lv_obj_t *eos_ui_text_field(lv_obj_t *parent, const char *placeholder, void (*callback)(const char *text))
{
    eos_ui_text_field_leave();
    s_submit = callback;
    s_lines = false;
    s_field = lv_textarea_create(parent);
    lv_textarea_set_one_line(s_field, true);
    lv_textarea_set_placeholder_text(s_field, placeholder);
    lv_obj_set_style_pad_ver(s_field, eos_ui_layout()->level == EOS_UI_SMALL ? 2 : 6, 0);
    lv_obj_add_event_cb(s_field, field_touched, LV_EVENT_CLICKED, NULL);
    lv_group_focus_obj(s_field);
    return s_field;
}

void eos_ui_text_area(lv_obj_t *area)
{
    eos_ui_text_field_leave();
    s_lines = true;
    s_field = area;
    lv_obj_remove_event_cb(area, field_touched);        /* from the last time */
    lv_obj_add_event_cb(area, field_touched, LV_EVENT_CLICKED, NULL);
    lv_group_add_obj(lv_group_get_default(), area);
    lv_group_focus_obj(area);
}
