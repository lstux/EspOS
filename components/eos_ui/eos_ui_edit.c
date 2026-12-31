/*
 * The text editor. One file at a time, in a text area that outlives the screen while it has changes: going home or
 * to the recent apps loses nothing.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_console.h"
#include "esp_heap_caps.h"
#include "eos_display.h"

#define MAX_SIZE (8 * 1024)     /* LVGL goes through the whole text for each key: around 0.15 s at this size */
#define SPARE_MEMORY 4096       /* left to the rest of the system */
#define PART_SUFFIX ".part"

static char s_path[EOS_PATH_MAX];
static lv_obj_t *s_area;        /* NULL when no file is open */
static bool s_changed;          /* since the file was opened or saved */
static bool s_crlf;             /* the lines of the file end with \r\n, and those of the area with \n */
static const char *s_message;   /* shown instead of the name, or NULL */
static lv_obj_t *s_label;       /* only valid while the editor is shown */

static const eos_screen_t s_screen, s_question;

const char *eos_ui_edit_unsaved(void) { return s_area && s_changed ? s_path : NULL; }

static void refresh_label(void)
{
    if (s_message) lv_label_set_text_static(s_label, s_message);
    else lv_label_set_text_fmt(s_label, "%s%s", s_changed ? "* " : "", strrchr(s_path, '/') + 1);
}

/* ---- Files ---- */

/* What LVGL can show and give back unchanged */
static bool is_text(const char *text, size_t size)
{
    size_t i = 0;
    while (i < size) {
        const unsigned char c = text[i++];
        int more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (c == 0 || more < 0) return false;
        for (; more > 0; more--) {
            if (i == size || (text[i++] & 0xC0) != 0x80) return false;
        }
    }
    return true;
}

static bool has_memory(size_t size) { return heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= size + SPARE_MEMORY; }

/* @param[out] text to free. @return NULL, or what went wrong */
static const char *read_file(char **text)
{
    static char too_large[sizeof(TXT_EDIT_TOO_LARGE) + 8];
    *text = NULL;
    struct stat st;
    FILE *file = NULL;
    if (stat(s_path, &st) == 0) {
        if (S_ISDIR(st.st_mode)) return TXT_EDIT_UNREADABLE;
        if (st.st_size > MAX_SIZE) {
            snprintf(too_large, sizeof(too_large), TXT_EDIT_TOO_LARGE, MAX_SIZE / 1024);
            return too_large;
        }
        file = fopen(s_path, "rb");
        if (!file) return TXT_EDIT_UNREADABLE;
    } else {
        st.st_size = 0;         /* a new file */
    }
    const char *error = NULL;
    size_t size = 0;
    if (has_memory(st.st_size)) *text = malloc(st.st_size + 1);
    if (!*text) error = TXT_EDIT_NO_MEMORY;
    else if (file) size = fread(*text, 1, st.st_size, file);
    if (!error && size != st.st_size) error = TXT_EDIT_UNREADABLE;
    if (!error && !is_text(*text, size)) error = TXT_EDIT_NOT_TEXT;
    if (file) fclose(file);
    if (error) return error;

    (*text)[size] = '\0';
    const char *end = strchr(*text, '\n');
    s_crlf = end && end > *text && end[-1] == '\r';
    char *out = *text;
    for (const char *in = *text; *in; in++) {
        if (in[0] != '\r' || in[1] != '\n') *out++ = *in;
    }
    *out = '\0';
    return has_memory(size) ? NULL : TXT_EDIT_NO_MEMORY;       /* for the copy in the text area */
}

static bool write_text(FILE *file)
{
    const char *text = lv_textarea_get_text(s_area);
    if (!s_crlf) return fputs(text, file) >= 0;
    while (*text) {
        const size_t len = strcspn(text, "\n");
        if (fwrite(text, 1, len, file) != len) return false;
        text += len;
        if (!*text) break;
        if (fputs("\r\n", file) < 0) return false;
        text++;
    }
    return true;
}

/* The old file stays until the new one is complete */
static bool save(void)
{
    char part[EOS_PATH_MAX];
    if (snprintf(part, sizeof(part), "%s" PART_SUFFIX, s_path) >= sizeof(part)) return false;
    FILE *file = fopen(part, "wb");
    if (!file) return false;
    bool ok = write_text(file);
    if (fclose(file) != 0) ok = false;
    if (!ok) {
        unlink(part);
        return false;
    }
    if (rename(part, s_path) != 0) {
        /* FAT doesn't rename over a file */
        if (unlink(s_path) != 0) {
            unlink(part);       /* something else is using the old one */
            return false;
        }
        if (rename(part, s_path) != 0) return false;
    }
    s_changed = false;
    return true;
}

/* ---- Editor ---- */

static void text_changed(lv_event_t *event)
{
    if (s_changed && !s_message) return;
    s_changed = true;
    s_message = NULL;
    refresh_label();
}

/* LVGL stops the board when it has no memory for a longer text */
static void before_insertion(lv_event_t *event)
{
    const char *added = lv_event_get_param(event);
    if (added[0] == LV_KEY_DEL) return;         /* a deletion */
    const size_t size = strlen(lv_textarea_get_text(s_area)) + strlen(added);
    if (size <= MAX_SIZE && has_memory(size)) return;
    lv_textarea_set_insert_replace(s_area, "");
    s_message = TXT_EDIT_FULL;
    refresh_label();
}

static const char *open_file(lv_obj_t *content)
{
    static lv_font_t font;
    char *text;
    const char *error = read_file(&text);
    if (!error) {
        font = *eos_ui_layout()->mono;
        font.fallback = eos_ui_layout()->text;         /* it has a few more characters */
        s_changed = false;
        s_area = lv_textarea_create(content);
        lv_obj_set_width(s_area, lv_pct(100));
        lv_obj_set_flex_grow(s_area, 1);
        lv_obj_set_style_text_font(s_area, &font, 0);
        lv_obj_set_style_text_line_space(s_area, 2, 0);
        lv_obj_set_style_radius(s_area, 0, 0);
        lv_obj_set_style_border_width(s_area, 0, 0);
        lv_obj_set_style_outline_width(s_area, 0, LV_STATE_FOCUS_KEY);
        lv_obj_set_style_pad_hor(s_area, eos_ui_px(8), 0);
        lv_obj_set_style_pad_ver(s_area, 2, 0);
        lv_obj_update_layout(s_area);           /* wraps the text only once */
        lv_textarea_set_text(s_area, text);
        lv_textarea_set_cursor_pos(s_area, 0);
        lv_obj_add_event_cb(s_area, before_insertion, LV_EVENT_INSERT, NULL);
        lv_obj_add_event_cb(s_area, text_changed, LV_EVENT_VALUE_CHANGED, NULL);
    }
    free(text);
    return error;
}

static void save_touched(lv_event_t *event)
{
    s_message = save() ? TXT_SAVED : TXT_NOT_SAVED;
    refresh_label();
}

static void build_editor(lv_obj_t *content)
{
    const int height = eos_ui_layout()->title_height, line = lv_font_get_line_height(eos_ui_layout()->text);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *bar = lv_obj_create(content);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, lv_pct(100), height);
    s_label = lv_label_create(bar);
    lv_label_set_long_mode(s_label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(s_label, eos_ui_width() - eos_ui_px(eos_ui_touch() ? 76 : 28), line);
    lv_obj_set_pos(s_label, eos_ui_px(14), (height - line) / 2);
    if (!s_area) {
        const char *error = open_file(content);
        if (error) {
            refresh_label();
            eos_ui_text(content, error);
            return;
        }
    }
    /* The buttons have a menu instead, when leaving */
    if (eos_ui_touch()) {
        lv_obj_t *button = lv_button_create(bar);
        lv_group_remove_obj(button);
        lv_obj_remove_style_all(button);
        lv_obj_set_size(button, eos_ui_px(52), height - eos_ui_px(2));
        lv_obj_align(button, LV_ALIGN_RIGHT_MID, -eos_ui_px(6), 0);
        lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(button, EOS_COLOR_ACCENT, 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(button, LV_OPA_50, LV_STATE_PRESSED);
        lv_obj_set_style_text_color(button, EOS_COLOR_ON_ACCENT, 0);
        lv_obj_t *icon = lv_label_create(button);
        lv_label_set_text(icon, LV_SYMBOL_SAVE);
        lv_obj_center(icon);
        lv_obj_add_event_cb(button, save_touched, LV_EVENT_CLICKED, NULL);
    }
    lv_obj_set_parent(s_area, content);
    lv_obj_set_hidden(s_area, false);
    lv_obj_set_style_bg_color(s_area, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_text_color(s_area, EOS_COLOR_TEXT, 0);
    lv_obj_set_style_border_color(s_area, EOS_COLOR_ACCENT, LV_PART_CURSOR | LV_STATE_FOCUSED);
    refresh_label();
    eos_ui_text_area(s_area);
}

static void leave_editor(void)
{
    if (!s_area) return;
    if (s_changed) {
        lv_obj_set_hidden(s_area, true);
        lv_obj_set_parent(s_area, lv_layer_sys());
    } else {
        s_area = NULL;          /* deleted with the screen */
    }
}

static void back_from_editor(void)
{
    if (eos_ui_edit_unsaved()) eos_ui_show(&s_question);
    else eos_ui_files();
}

static const eos_screen_t s_screen = { .build = build_editor, .back = back_from_editor, .leave = leave_editor };

static void show_editor(void)
{
    s_message = NULL;
    eos_ui_show(&s_screen);
}

/* ---- What to do with the changes ---- */

static void close_file(void)
{
    lv_obj_delete(s_area);
    s_area = NULL;
    eos_ui_files();
}

static void save_and_close(lv_event_t *event)
{
    if (save()) {
        close_file();
        return;
    }
    s_message = TXT_NOT_SAVED;
    eos_ui_show(&s_screen);
}

static void discard(lv_event_t *event) { close_file(); }

static void keep_editing(lv_event_t *event) { show_editor(); }

static void build_question(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    eos_ui_text(list, s_path);
    lv_group_focus_obj(eos_ui_button(list, LV_SYMBOL_SAVE, TXT_SAVE_AND_CLOSE, NULL, save_and_close, NULL));
    eos_ui_button(list, LV_SYMBOL_EDIT, TXT_KEEP_EDITING, NULL, keep_editing, NULL);
    eos_ui_button(list, LV_SYMBOL_TRASH, TXT_DISCARD, NULL, discard, NULL);
}

static const eos_screen_t s_question = { .title = TXT_UNSAVED, .build = build_question, .back = show_editor };

void eos_ui_edit(const char *path)
{
    const char *unsaved = eos_ui_edit_unsaved();
    if (unsaved && strcmp(path, unsaved) != 0) {
        eos_ui_files_select(unsaved);
        eos_ui_show(&s_question);
        return;
    }
    if (path != s_path) strlcpy(s_path, path, sizeof(s_path));
    eos_ui_files_select(s_path);
    show_editor();
}

/* ---- Command ---- */

static int cmd_edit(int argc, char **argv)
{
    char path[EOS_PATH_MAX];
    struct stat st;
    if (argc != 2) {
        printf("usage: edit FILE\n");
        return 2;
    }
    if (!eos_path_resolve(argv[1], path, sizeof(path)) || !strchr(path + 1, '/') || (stat(path, &st) == 0 && S_ISDIR(st.st_mode))) {
        printf("edit: %s: not a file\n", argv[1]);
        return 1;
    }
    eos_display_lock();
    eos_ui_edit(path);
    eos_display_unlock();
    return 0;
}

void eos_ui_edit_start(void)
{
    const esp_console_cmd_t command = { .command = "edit", .help = "Edit a text file on the screen", .hint = "FILE", .func = cmd_edit };
    esp_console_cmd_register(&command);
}
