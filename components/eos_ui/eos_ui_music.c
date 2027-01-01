/*
 * Music: the MP3 and WAV files of the SD card and of /data, played by eos_player in the background.
 * It goes on when the screen is left, and to the next file at the end of one.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_audio.h"
#include "eos_player.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MOST_TRACKS 300
#define DEPTH 3

static char **s_tracks;
static int s_count, s_index = -1;
static bool s_following;        /* this app started what plays: the next one follows */
static bool s_from_files;
static lv_timer_t *s_watch;

static lv_obj_t *s_title, *s_time, *s_filled, *s_play_label;     /* only while the screen is shown */

/* ---- The list ---- */

static void forget(void)
{
    for (int i = 0; i < s_count; i++) free(s_tracks[i]);
    free(s_tracks);
    s_tracks = NULL;
    s_count = 0;
    s_index = -1;
}

static void scan(const char *folder, int depth)
{
    DIR *dir = opendir(folder);
    if (!dir) return;
    const struct dirent *entry;
    while (s_count < MOST_TRACKS && (entry = readdir(dir)) != NULL) {
        char path[EOS_PATH_MAX];
        if (entry->d_name[0] == '.' || snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name) >= (int)sizeof(path)) continue;
        if (entry->d_type == DT_DIR) {
            if (depth > 1) scan(path, depth - 1);
        } else if (eos_player_accepts(path)) {
            char *copy = strdup(path);
            if (copy) s_tracks[s_count++] = copy;
        }
    }
    closedir(dir);
}

static int compare(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

/* Reads the folders again, and finds what plays in the new list */
static void make_list(const char *folder, int depth)
{
    forget();
    s_tracks = malloc(MOST_TRACKS * sizeof(*s_tracks));
    if (!s_tracks) return;
    if (folder) {
        scan(folder, depth);
    } else {
        scan("/sd", DEPTH);
        scan("/data", DEPTH);
    }
    qsort(s_tracks, s_count, sizeof(*s_tracks), compare);
    eos_player_status_t status;
    eos_player_status(&status);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_tracks[i], status.path) == 0) s_index = i;
    }
}

static const char *name_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* ---- Playing ---- */

static void refresh(void)
{
    if (!s_title) return;
    eos_player_status_t status;
    eos_player_status(&status);
    const bool ours = s_index >= 0 && status.path[0] && strcmp(s_tracks[s_index], status.path) == 0;
    lv_label_set_text(s_title, status.path[0] ? name_of(status.path) : TXT_MUSIC_CHOOSE);
    if (!status.playing && status.error != ESP_OK && ours) {
        lv_label_set_text(s_time, TXT_MUSIC_CANNOT);
    } else if (status.playing) {
        lv_label_set_text_fmt(s_time, "%d:%02d / %d:%02d    " LV_SYMBOL_VOLUME_MID " %d %%", status.seconds / 60, status.seconds % 60,
                              status.duration / 60, status.duration % 60, eos_audio_volume());
    } else {
        lv_label_set_text_fmt(s_time, LV_SYMBOL_VOLUME_MID " %d %%", eos_audio_volume());
    }
    const int percent = status.playing && status.duration > 0 ? LV_MIN(100 * status.seconds / status.duration, 100) : 0;
    lv_obj_set_width(s_filled, lv_pct(percent));
    lv_label_set_text(s_play_label, status.playing && !status.paused ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

static void play(int index)
{
    if (index < 0 || index >= s_count) return;
    s_index = index;
    s_following = eos_player_play(s_tracks[index]) == ESP_OK;
    refresh();
}

/* Runs whatever the screen: the next file follows */
static void watch(lv_timer_t *timer)
{
    eos_player_status_t status;
    eos_player_status(&status);
    if (s_following && !status.playing) {
        s_following = false;
        if (status.error == ESP_OK && s_index >= 0 && s_index + 1 < s_count && strcmp(s_tracks[s_index], status.path) == 0) play(s_index + 1);
    }
    refresh();
}

/* ---- Buttons ---- */

static void chosen(lv_event_t *event) { play((intptr_t)lv_event_get_user_data(event)); }

static void previous(lv_event_t *event)
{
    if (s_count) play(s_index > 0 ? s_index - 1 : s_count - 1);
}

static void next(lv_event_t *event)
{
    if (s_count) play((s_index + 1) % s_count);
}

static void play_pause(lv_event_t *event)
{
    eos_player_status_t status;
    eos_player_status(&status);
    if (status.playing) eos_player_pause(!status.paused);
    else play(s_index < 0 ? 0 : s_index);
    refresh();
}

static void stop(lv_event_t *event)
{
    s_following = false;
    eos_player_stop();
    refresh();
}

static void volume(lv_event_t *event)
{
    eos_audio_set_volume(eos_audio_volume() + (intptr_t)lv_event_get_user_data(event));
    refresh();
}

static lv_obj_t *add_button(lv_obj_t *bar, const char *text, lv_event_cb_t clicked, intptr_t data)
{
    const int side = eos_ui_layout()->title_height;
    lv_obj_t *object = lv_button_create(bar);
    lv_group_remove_obj(object);
    lv_obj_remove_style_all(object);
    lv_obj_set_size(object, side * 2, side);
    lv_obj_set_style_radius(object, eos_ui_px(8), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(object, EOS_COLOR_SURFACE, 0);
    lv_obj_add_event_cb(object, clicked, LV_EVENT_CLICKED, (void *)data);
    lv_obj_t *label = lv_label_create(object);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, EOS_COLOR_TEXT, 0);
    lv_obj_center(label);
    return label;
}

/* ---- Screen ---- */

static lv_obj_t *add_box(lv_obj_t *parent, int width, int height)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, width, height);
    lv_obj_set_scrollable(box, false);
    return box;
}

static void build(lv_obj_t *content)
{
    const int width = eos_ui_width(), total = lv_obj_get_style_height(content, 0), gap = eos_ui_px(6);
    const int line = lv_font_get_line_height(eos_ui_layout()->text);
    const int bar_height = 2 * line + eos_ui_layout()->title_height + 5 * gap;
    lv_obj_set_scrollable(content, false);

    lv_obj_t *top = add_box(content, width, total - bar_height);
    lv_obj_t *list = eos_ui_list(top);
    for (int i = 0; i < s_count; i++) eos_ui_button(list, LV_SYMBOL_AUDIO, name_of(s_tracks[i]), NULL, chosen, (void *)(intptr_t)i);
    if (!s_count) eos_ui_text(list, TXT_MUSIC_NONE);

    lv_obj_t *player = add_box(content, width, bar_height);
    lv_obj_set_pos(player, 0, total - bar_height);
    s_title = lv_label_create(player);
    lv_obj_set_width(s_title, width - 4 * gap);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, gap);
    s_time = lv_label_create(player);
    lv_obj_set_style_text_color(s_time, EOS_COLOR_MUTED, 0);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, gap + line);
    lv_obj_t *track = add_box(player, width - 8 * gap, LV_MAX(gap / 2, 3));
    lv_obj_align(track, LV_ALIGN_TOP_MID, 0, 2 * gap + 2 * line);
    lv_obj_set_style_bg_color(track, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    s_filled = add_box(track, 0, lv_pct(100));
    lv_obj_set_style_bg_color(s_filled, EOS_COLOR_ACCENT, 0);
    lv_obj_set_style_bg_opa(s_filled, LV_OPA_COVER, 0);

    lv_obj_t *bar = add_box(player, width, eos_ui_layout()->title_height);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -gap);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, 2 * gap, 0);
    add_button(bar, LV_SYMBOL_VOLUME_MID " -", volume, -10);
    add_button(bar, LV_SYMBOL_PREV, previous, 0);
    s_play_label = add_button(bar, LV_SYMBOL_PLAY, play_pause, 0);
    add_button(bar, LV_SYMBOL_STOP, stop, 0);
    add_button(bar, LV_SYMBOL_NEXT, next, 0);
    add_button(bar, LV_SYMBOL_VOLUME_MAX " +", volume, 10);
    refresh();
}

static void leave(void) { s_title = s_time = s_filled = s_play_label = NULL; }

static void back(void)
{
    if (s_from_files) eos_ui_files();
    else eos_ui_home();
}

static void show(void)
{
    static const eos_screen_t screen = { .build = build, .back = back, .leave = leave };
    if (!s_watch) s_watch = lv_timer_create(watch, 500, NULL);
    eos_ui_show(&screen);
}

void eos_ui_music(void)
{
    s_from_files = false;
    make_list(NULL, DEPTH);
    show();
}

void eos_ui_music_open(const char *path)
{
    char folder[EOS_PATH_MAX];
    strlcpy(folder, path, sizeof(folder));
    char *slash = strrchr(folder, '/');
    if (slash) *slash = '\0';
    s_from_files = true;
    make_list(folder, 1);
    show();
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_tracks[i], path) == 0) {
            play(i);
            break;
        }
    }
}
