/* The files of the board: folders, text files to edit, new ones. The rest is done from the web page or the shell. */
#include "eos_ui_priv.h"
#include "eos_audio.h"
#include "eos_player.h"
#include "eos_ui_text.h"
#include "eos.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_ENTRIES 200
#define PAGE_SIZE 20            /* each line takes about 1 KB of RAM */

static char s_folder[EOS_PATH_MAX] = "/";
static char s_selected[EOS_PATH_MAX];   /* name of the entry to select, or "" */
static char **s_entries;        /* 'd' for a folder or 'f' for a file, then the name */
static int s_count, s_page;

static eos_screen_t s_screen;

static bool at_root(void) { return !s_folder[1]; }

/* @return false when the path is too long */
static bool join(char *out, const char *name)
{
    return snprintf(out, EOS_PATH_MAX, "%s/%s", at_root() ? "" : s_folder, name) < EOS_PATH_MAX;
}

static void leave_files(void)
{
    for (int i = 0; i < s_count; i++) free(s_entries[i]);
    free(s_entries);
    s_entries = NULL;
    s_count = 0;
}

/* Folders first */
static int compare(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

/* @return false when there is not enough memory */
static bool read_folder(void)
{
    DIR *dir = opendir(s_folder);
    if (!dir) return true;              /* deleted in the meantime: nothing to show */
    s_entries = malloc(MAX_ENTRIES * sizeof(*s_entries));
    const struct dirent *entry;
    bool ok = s_entries != NULL;
    while (ok && s_count < MAX_ENTRIES && (entry = readdir(dir)) != NULL) {
        const size_t size = strlen(entry->d_name) + 2;
        char *line = malloc(size);
        ok = line != NULL;
        if (!ok) break;
        snprintf(line, size, "%c%s", entry->d_type == DT_DIR ? 'd' : 'f', entry->d_name);
        s_entries[s_count++] = line;
    }
    closedir(dir);
    if (s_entries) qsort(s_entries, s_count, sizeof(*s_entries), compare);
    return ok;
}

static void open_entry(lv_event_t *event)
{
    const char *entry = s_entries[(intptr_t)lv_event_get_user_data(event)];
    char path[EOS_PATH_MAX];
    if (!join(path, entry + 1)) return;
    if (entry[0] == 'f') {
#if CONFIG_EOS_AUDIO
        if (eos_audio_present() && eos_player_accepts(path)) {
            strlcpy(s_selected, entry + 1, sizeof(s_selected));
            eos_ui_music_open(path);
            return;
        }
#endif
#if CONFIG_EOS_UI_HUGE
        if (eos_ui_images_available() && eos_ui_images_accepts(path)) {
            strlcpy(s_selected, entry + 1, sizeof(s_selected));
            eos_ui_images_open(path);
            return;
        }
#endif
        eos_ui_edit(path);
        return;
    }
    strcpy(s_folder, path);
    s_selected[0] = '\0';
    s_page = 0;
    eos_ui_files();
}

static void change_page(lv_event_t *event)
{
    s_page += (intptr_t)lv_event_get_user_data(event);
    s_selected[0] = '\0';
    eos_ui_files();
}

/* ---- New file ---- */

static lv_obj_t *s_message;

static void create(const char *name)
{
    char path[EOS_PATH_MAX];
    if (!name[0]) return;
    if (!strchr(name, '/') && join(path, name)) eos_ui_edit(path);
    else lv_label_set_text(s_message, TXT_NEW_FILE_RULES);
}

static void build_new(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    s_message = eos_ui_text(list, TXT_NEW_FILE_HINT);
    lv_obj_set_width(eos_ui_text_field(list, "", create), lv_pct(100));
}

static void ask_name(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = TXT_NEW_FILE, .build = build_new, .back = eos_ui_files };
    eos_ui_show(&screen);
}

/* ---- Screen ---- */

static void resume_editor(lv_event_t *event) { eos_ui_edit(eos_ui_edit_unsaved()); }

static void build_files(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content), *focused = NULL;
    const bool complete = read_folder();
    for (int i = 0; i < s_count && s_selected[0]; i++) {
        if (strcmp(s_entries[i] + 1, s_selected) == 0) s_page = i / PAGE_SIZE;
    }
    if (s_page * PAGE_SIZE >= s_count) s_page = 0;

    const char *unsaved = eos_ui_edit_unsaved();
    if (unsaved) eos_ui_button(list, LV_SYMBOL_EDIT, unsaved, TXT_UNSAVED, resume_editor, NULL);
    if (!at_root()) eos_ui_button(list, LV_SYMBOL_PLUS, TXT_NEW_FILE, NULL, ask_name, NULL);
    if (s_page > 0) eos_ui_button(list, LV_SYMBOL_UP, TXT_PREVIOUS_FILES, NULL, change_page, (void *)-1);
    const int end = LV_MIN((s_page + 1) * PAGE_SIZE, s_count);
    for (int i = s_page * PAGE_SIZE; i < end; i++) {
        const char *entry = s_entries[i];
        lv_obj_t *button = eos_ui_button(list, entry[0] == 'd' ? LV_SYMBOL_DIRECTORY : LV_SYMBOL_FILE, entry + 1, NULL, open_entry, (void *)(intptr_t)i);
        if (!focused || strcmp(entry + 1, s_selected) == 0) focused = button;
    }
    if (end < s_count) eos_ui_button(list, LV_SYMBOL_DOWN, TXT_NEXT_FILES, NULL, change_page, (void *)1);
    if (!complete) {
        eos_ui_text(list, TXT_NO_FILES_MEMORY);
    } else if (s_count == 0) {
        eos_ui_text(list, TXT_EMPTY_FOLDER);
    } else if (s_count == MAX_ENTRIES) {
        char text[64];
        snprintf(text, sizeof(text), TXT_TOO_MANY_FILES, MAX_ENTRIES);
        eos_ui_text(list, text);
    }
    if (focused) lv_group_focus_obj(focused);
}

void eos_ui_files_select(const char *path)
{
    const char *name = strrchr(path, '/');
    strlcpy(s_selected, name + 1, sizeof(s_selected));
    snprintf(s_folder, sizeof(s_folder), "%.*s", name == path ? 1 : (int)(name - path), path);
    s_page = 0;
}

static void go_up(void)
{
    if (at_root()) {
        eos_ui_home();
        return;
    }
    char path[EOS_PATH_MAX];
    strcpy(path, s_folder);
    eos_ui_files_select(path);
    eos_ui_files();
}

static eos_screen_t s_screen = { .build = build_files, .back = go_up, .leave = leave_files };

void eos_ui_files(void)
{
    struct stat st;
    if (stat(s_folder, &st) != 0) strcpy(s_folder, "/");        /* deleted, or the SD card is out */
    s_screen.title = at_root() ? TXT_FILES : s_folder;
    eos_ui_show(&s_screen);
}
