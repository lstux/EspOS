/*
 * Music: the MP3 and WAV files of the SD card and of /data, played by eos_player in the background.
 * It goes on when the screen is left, and to the next file at the end of one.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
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

/* For the alarm clock: each file, without touching the list of the screen */
void eos_ui_music_each(void (*visit)(const char *path, void *context), void *context)
{
    char **tracks = s_tracks;
    const int count = s_count, index = s_index;
    s_tracks = NULL;
    s_count = 0;
    make_list(NULL, DEPTH);
    for (int i = 0; i < s_count; i++) visit(s_tracks[i], context);
    forget();
    s_tracks = tracks;
    s_count = count;
    s_index = index;
}

/* ---- Playing ---- */

static void play(int index);

static const char *title(void) { return s_index >= 0 && s_index < s_count ? name_of(s_tracks[s_index]) : ""; }

static void step(int by)
{
    if (s_count) play(s_index < 0 ? 0 : (s_index + by + s_count) % s_count);
}

/* The next file follows */
static void tick(void)
{
    eos_player_status_t status;
    eos_player_status(&status);
    if (s_following && !status.playing) {
        s_following = false;
        if (status.ended && s_index >= 0 && s_index + 1 < s_count) play(s_index + 1);
    }
}

static const eos_media_source_t s_source = { .title = title, .step = step, .tick = tick };

static void play(int index)
{
    if (index < 0 || index >= s_count) return;
    s_index = index;
    s_following = eos_player_play(s_tracks[index]) == ESP_OK;
    eos_ui_media_playing(&s_source, s_tracks[index]);
}

/* ---- Screen ---- */

static void chosen(lv_event_t *event) { play((intptr_t)lv_event_get_user_data(event)); }

static void build(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_media_page(content, EOS_MEDIA_MUSIC);
    for (int i = 0; i < s_count; i++) eos_ui_button(list, LV_SYMBOL_AUDIO, name_of(s_tracks[i]), NULL, chosen, (void *)(intptr_t)i);
    if (!s_count) eos_ui_text(list, TXT_MUSIC_NONE);
}

static void back(void)
{
    if (s_from_files) eos_ui_files();
    else eos_ui_home();
}

static void show(void)
{
    static const eos_screen_t screen = { .build = build, .back = back, .leave = eos_ui_media_leave };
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
