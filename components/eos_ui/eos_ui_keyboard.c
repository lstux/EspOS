/* Text entry, with the keyboard face or with an on-screen AZERTY keyboard and the front buttons. */
#include "eos_ui_priv.h"

static lv_obj_t *s_field;
static lv_obj_t *s_keyboard;
static void (*s_submit)(const char *text);

#define KEY(width) (LV_BUTTONMATRIX_CTRL_NO_REPEAT | (width))
#define SPECIAL(width) (LV_BUTTONMATRIX_CTRL_NO_REPEAT | LV_BUTTONMATRIX_CTRL_CHECKED | (width))

static const char *const s_lower[] = {
    "a", "z", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
    "q", "s", "d", "f", "g", "h", "j", "k", "l", "m", "\n",
    "ABC", "w", "x", "c", "v", "b", "n", LV_SYMBOL_BACKSPACE, "\n",
    "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, "",
};
static const char *const s_upper[] = {
    "A", "Z", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
    "Q", "S", "D", "F", "G", "H", "J", "K", "L", "M", "\n",
    "abc", "W", "X", "C", "V", "B", "N", LV_SYMBOL_BACKSPACE, "\n",
    "1#", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, "",
};
static const char *const s_symbols[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
    "+", "-", "*", "/", "=", "%", "&", "@", "#", "$", "\n",
    "!", "?", ".", ",", ":", ";", "'", "\"", "_", LV_SYMBOL_BACKSPACE, "\n",
    "(", ")", "[", "]", "{", "}", "<", ">", "\\", "|", "\n",
    "abc", LV_SYMBOL_LEFT, " ", "~", "^", "`", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, "",
};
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

static void open_keyboard(void)
{
    s_keyboard = lv_keyboard_create(lv_screen_active());
    lv_group_remove_obj(s_keyboard);        /* it gets its keys from eos_ui_text_field_key() */
    lv_obj_set_size(s_keyboard, lv_pct(100), eos_ui_layout()->keyboard_height);
    lv_obj_align(s_keyboard, LV_ALIGN_BOTTOM_MID, 0, -eos_ui_layout()->navigation_height);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_TEXT_LOWER, s_lower, s_letters_ctrl);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_TEXT_UPPER, s_upper, s_letters_ctrl);
    lv_keyboard_set_map(s_keyboard, LV_KEYBOARD_MODE_SPECIAL, s_symbols, s_symbols_ctrl);
    lv_keyboard_set_textarea(s_keyboard, s_field);
    lv_buttonmatrix_set_selected_button(s_keyboard, 0);
    lv_obj_add_state(s_keyboard, LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(s_keyboard, keyboard_ready, LV_EVENT_READY, NULL);
    if (eos_ui_layout()->level == EOS_UI_SMALL) {
        lv_obj_set_style_pad_all(s_keyboard, 2, 0);
        lv_obj_set_style_pad_gap(s_keyboard, 1, 0);
        lv_obj_set_style_text_letter_space(s_keyboard, -1, LV_PART_ITEMS);
    }

    /* Keeps the field in sight, just above the keyboard */
    lv_obj_t *list = lv_obj_get_parent(s_field);
    lv_obj_set_style_pad_bottom(list, eos_ui_layout()->keyboard_height, 0);
    lv_obj_update_layout(lv_screen_active());
    lv_area_t field, keyboard;
    lv_obj_get_coords(s_field, &field);
    lv_obj_get_coords(s_keyboard, &keyboard);
    if (field.y2 + 3 > keyboard.y1) lv_obj_scroll_by(list, 0, keyboard.y1 - field.y2 - 3, LV_ANIM_OFF);

    eos_ui_navigation(false);       /* holding left or right moves along the keyboard */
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

bool eos_ui_text_field_key(eos_key_t key)
{
    if (!s_field) return false;
    if (s_keyboard && on_keyboard(key)) return true;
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
    switch (key) {
        case EOS_KEY_BACKSPACE: lv_textarea_delete_char(s_field); return true;
        case EOS_KEY_DELETE: lv_textarea_delete_char_forward(s_field); return true;
        case EOS_KEY_LEFT: lv_textarea_cursor_left(s_field); return true;
        case EOS_KEY_RIGHT: lv_textarea_cursor_right(s_field); return true;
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
    s_field = lv_textarea_create(parent);
    lv_textarea_set_one_line(s_field, true);
    lv_textarea_set_placeholder_text(s_field, placeholder);
    lv_obj_set_style_pad_ver(s_field, eos_ui_layout()->level == EOS_UI_SMALL ? 2 : 6, 0);
    lv_group_focus_obj(s_field);
    return s_field;
}
