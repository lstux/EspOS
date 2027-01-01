/*
 * Pictures: the JPEG and BMP files of the SD card and of /data, one at a time, fitted to the display.
 * A swipe, a touch on the left or right side, or the arrows go to the next one; a touch in the middle hides the name.
 * Opened from the files, it goes through the pictures of that folder.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_image.h"
#include "eos_picture.h"
#include "esp_heap_caps.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MOST_PICTURES 1000
#define MOST_FILE (16 * 1024 * 1024)
#define DEPTH 3
#define SWIPE 60            /* pixels */

static char **s_paths;
static int s_count, s_index;
static bool s_from_files, s_named = true;

static lv_obj_t *s_image, *s_name, *s_note;     /* only while the screen is shown */
static lv_timer_t *s_loading;
static uint16_t *s_shown;
static lv_image_dsc_t s_dsc;
static int s_width, s_height, s_pressed_x;

bool eos_ui_images_available(void) { return heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0; }

bool eos_ui_images_accepts(const char *path)
{
    const char *dot = strrchr(path, '.');
    return dot && (strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0 || strcasecmp(dot, ".bmp") == 0);
}

/* ---- The list ---- */

static void forget(void)
{
    for (int i = 0; i < s_count; i++) free(s_paths[i]);
    free(s_paths);
    s_paths = NULL;
    s_count = s_index = 0;
}

static void scan(const char *folder, int depth)
{
    DIR *dir = opendir(folder);
    if (!dir) return;
    const struct dirent *entry;
    while (s_count < MOST_PICTURES && (entry = readdir(dir)) != NULL) {
        char path[EOS_PATH_MAX];
        if (entry->d_name[0] == '.' || snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name) >= (int)sizeof(path)) continue;
        if (entry->d_type == DT_DIR) {
            if (depth > 1) scan(path, depth - 1);
        } else if (eos_ui_images_accepts(path)) {
            char *copy = strdup(path);
            if (copy) s_paths[s_count++] = copy;
        }
    }
    closedir(dir);
}

static int compare(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

static void make_list(const char *folder, int depth)
{
    forget();
    s_paths = malloc(MOST_PICTURES * sizeof(*s_paths));
    if (!s_paths) return;
    if (folder) {
        scan(folder, depth);
    } else {
        scan("/sd", DEPTH);
        scan("/data", DEPTH);
    }
    qsort(s_paths, s_count, sizeof(*s_paths), compare);
}

/* ---- One picture ---- */

static bool load(const char *path)
{
    struct stat info;
    if (stat(path, &info) != 0 || info.st_size <= 0 || info.st_size > MOST_FILE) return false;
    uint8_t *data = heap_caps_malloc(info.st_size, MALLOC_CAP_SPIRAM);
    FILE *file = data ? fopen(path, "rb") : NULL;
    const bool read = file && fread(data, 1, info.st_size, file) == (size_t)info.st_size;
    if (file) fclose(file);
    uint16_t *pixels = NULL;
    int width = 0, height = 0, orientation = 1;
    bool ok = false;
    if (read && info.st_size > 2 && data[0] == 'B') {
        ok = eos_picture_bmp_decode(data, info.st_size, &pixels, &width, &height) == 0;
    } else if (read) {
        orientation = eos_picture_exif_orientation(data, info.st_size);
        /* Divided by the decoder until it is at most twice the display, then averaged down: the memory stays small */
        const int most = 2 * LV_MAX(s_width, s_height);
        ok = eos_jpeg_decode(data, info.st_size, most, most, &pixels, &width, &height) == ESP_OK;
    }
    free(data);
    if (ok) eos_picture_fit(pixels, width, height, orientation, s_shown, s_width, s_height);
    free(pixels);
    return ok;
}

static void show_name(void)
{
    if (!s_count) return;
    const char *slash = strrchr(s_paths[s_index], '/');
    lv_label_set_text_fmt(s_name, "%d/%d  %s", s_index + 1, s_count, slash ? slash + 1 : s_paths[s_index]);
    lv_obj_set_hidden(s_name, !s_named);
}

static void load_now(lv_timer_t *timer)
{
    lv_timer_delete(s_loading);
    s_loading = NULL;
    const bool ok = load(s_paths[s_index]);
    if (!ok) memset(s_shown, 0, (size_t)s_width * s_height * sizeof(uint16_t));
    lv_image_cache_drop(&s_dsc);
    lv_obj_invalidate(s_image);
    lv_label_set_text(s_note, TXT_IMAGES_CANNOT);
    lv_obj_set_hidden(s_note, ok);
    show_name();
}

/* Decoding takes a while: says so first, and starts once that is on the display */
static void request(void)
{
    if (!s_count || !s_image) return;
    lv_label_set_text(s_note, TXT_IMAGES_LOADING);
    lv_obj_set_hidden(s_note, false);
    show_name();
    if (!s_loading) s_loading = lv_timer_create(load_now, 60, NULL);
}

static void step(int by)
{
    if (s_count < 2) return;
    s_index = (s_index + by + s_count) % s_count;
    request();
}

/* ---- Input ---- */

static void touched(lv_event_t *event)
{
    const lv_event_code_t code = lv_event_get_code(event);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_RELEASED) return;
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    if (code == LV_EVENT_PRESSED) {
        s_pressed_x = point.x;
        return;
    }
    const int moved = point.x - s_pressed_x;
    if (moved > SWIPE) step(-1);
    else if (moved < -SWIPE) step(1);
    else if (point.x < s_width / 3) step(-1);
    else if (point.x > s_width * 2 / 3) step(1);
    else {
        s_named = !s_named;
        show_name();
    }
}

static bool on_key(eos_key_t key)
{
    switch (key) {
        case EOS_KEY_LEFT: case EOS_KEY_PREV: case EOS_KEY_UP: step(-1); return true;
        case EOS_KEY_RIGHT: case EOS_KEY_NEXT: case EOS_KEY_DOWN: case EOS_KEY_OK: case EOS_KEY_ENTER: case ' ': step(1); return true;
        default: return false;
    }
}

/* ---- Screen ---- */

static lv_obj_t *add_label(lv_obj_t *parent, lv_align_t align, int y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, "");
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_bg_color(label, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(label, LV_OPA_60, 0);
    lv_obj_set_style_radius(label, eos_ui_px(8), 0);
    lv_obj_set_style_pad_all(label, eos_ui_px(6), 0);
    lv_obj_align(label, align, 0, y);
    lv_obj_set_clickable(label, false);
    return label;
}

static void build(lv_obj_t *content)
{
    s_width = eos_ui_width();
    s_height = lv_obj_get_style_height(content, 0);
    s_image = s_name = s_note = NULL;
    lv_obj_set_scrollable(content, false);
    if (!s_count) {
        eos_ui_text(content, TXT_IMAGES_NONE);
        return;
    }
    const size_t size = (size_t)s_width * s_height * sizeof(uint16_t);
    if (!s_shown) s_shown = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM);
    if (!s_shown) {
        eos_ui_text(content, TXT_PAINT_NO_MEMORY);
        return;
    }
    s_dsc = (lv_image_dsc_t){
        .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = s_width, .h = s_height, .stride = s_width * sizeof(uint16_t) },
        .data_size = size, .data = (const uint8_t *)s_shown,
    };
    lv_image_cache_drop(&s_dsc);
    s_image = lv_image_create(content);
    lv_image_set_src(s_image, &s_dsc);
    lv_obj_set_pos(s_image, 0, 0);
    lv_obj_set_clickable(s_image, true);
    lv_obj_set_scrollable(s_image, false);
    lv_obj_add_event_cb(s_image, touched, LV_EVENT_ALL, NULL);
    s_name = add_label(content, LV_ALIGN_BOTTOM_MID, -eos_ui_px(6));
    s_note = add_label(content, LV_ALIGN_CENTER, 0);
    lv_obj_set_hidden(s_name, true);
    request();
}

static void leave(void)
{
    if (s_loading) lv_timer_delete(s_loading);
    s_loading = NULL;
    s_image = s_name = s_note = NULL;
    heap_caps_free(s_shown);
    s_shown = NULL;
}

static void back(void)
{
    if (s_from_files) eos_ui_files();
    else eos_ui_home();
}

static void show(void)
{
    static const eos_screen_t screen = { .build = build, .key = on_key, .back = back, .leave = leave };
    eos_ui_show(&screen);
}

void eos_ui_images(void)
{
    s_from_files = false;
    make_list(NULL, DEPTH);
    show();
}

void eos_ui_images_open(const char *path)
{
    char folder[EOS_PATH_MAX];
    strlcpy(folder, path, sizeof(folder));
    char *slash = strrchr(folder, '/');
    if (slash) *slash = '\0';
    s_from_files = true;
    make_list(folder, 1);
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_paths[i], path) == 0) s_index = i;
    }
    show();
}
