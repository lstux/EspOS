/*
 * The pictures of the radio and podcast screens. A task of its own reads the thumbnail kept on the SD card, or else
 * receives the picture, reduces it (eos_art.c) and keeps it there; a timer shows it once it is there. The thumbnails
 * stay in memory until the next start.
 */
#include "eos_ui_priv.h"
#include "eos_art.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MOST_PICTURES 128
#define MOST_WAITING 128
#define MOST_FILE (4 * 1024 * 1024)
#define SOURCE 512
#define FOLDER "/sd/.cache/art"

typedef enum { WANTED, READY, FAILED } state_t;

typedef struct {
    uint32_t key;
    int side;
    volatile state_t state;
    lv_image_dsc_t dsc;
    uint16_t *pixels;
    char source[SOURCE];        /* empty: only what the card already has */
} picture_t;

static picture_t *s_pictures;
static volatile int s_count;
static volatile bool s_working;
static struct { lv_obj_t *image, *instead; picture_t *picture; } s_waiting[MOST_WAITING];
static lv_timer_t *s_watch;

/* ---- The task ---- */

/* @return what was received, to heap_caps_free(), or NULL */
static uint8_t *receive(const char *url, size_t *size)
{
    const esp_http_client_config_t config = {
        .url = url, .user_agent = "EspOS", .timeout_ms = 8000, .buffer_size = 4096, .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    bool ok = client;
    for (int hop = 0; ok && hop < 5; hop++) {
        ok = esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0;
        if (!ok) break;
        const int status = esp_http_client_get_status_code(client);
        if (status == 200) break;
        ok = status >= 301 && status <= 308 && esp_http_client_set_redirection(client) == ESP_OK;
        esp_http_client_close(client);
    }
    uint8_t *data = NULL;
    size_t held = 0, room = 0;
    while (ok) {
        if (held == room) {
            room += 64 * 1024;
            uint8_t *more = room <= MOST_FILE ? heap_caps_realloc(data, room, MALLOC_CAP_SPIRAM) : NULL;
            if (!more) ok = false;
            else data = more;
            continue;
        }
        const int got = esp_http_client_read(client, (char *)data + held, room - held);
        if (got > 0) held += got;
        else {
            ok = got == 0 && esp_http_client_is_complete_data_received(client);
            break;
        }
    }
    if (client) esp_http_client_cleanup(client);
    if (!ok || !held) {
        heap_caps_free(data);
        return NULL;
    }
    *size = held;
    return data;
}

static uint8_t *read_file(const char *path, size_t *size)
{
    struct stat info;
    if (stat(path, &info) != 0 || info.st_size <= 0 || info.st_size > MOST_FILE) return NULL;
    uint8_t *data = heap_caps_malloc(info.st_size, MALLOC_CAP_SPIRAM);
    FILE *file = data ? fopen(path, "rb") : NULL;
    if (file && fread(data, 1, info.st_size, file) == (size_t)info.st_size) *size = info.st_size;
    else {
        heap_caps_free(data);
        data = NULL;
    }
    if (file) fclose(file);
    return data;
}

static bool make(picture_t *picture)
{
    const size_t bytes = (size_t)picture->side * picture->side * sizeof(uint16_t);
    char kept[64];
    snprintf(kept, sizeof(kept), FOLDER "/%08x-%d", (unsigned)picture->key, picture->side);
    FILE *file = fopen(kept, "rb");
    if (file) {
        const bool whole = fread(picture->pixels, 1, bytes, file) == bytes;
        fclose(file);
        if (whole) return true;
    }
    if (!picture->source[0]) return false;
    size_t size = 0;
    uint8_t *data = picture->source[0] == '/' ? read_file(picture->source, &size) : receive(picture->source, &size);
    if (!data && picture->source[0] != '/') {           /* the network has its bad moments */
        vTaskDelay(pdMS_TO_TICKS(1000));
        data = receive(picture->source, &size);
    }
    const bool ok = data && eos_art_thumbnail(data, size, picture->side, picture->pixels) == 0;
    const bool received = data != NULL;
    heap_caps_free(data);
    if (ok) {
        mkdir("/sd/.cache", 0755);
        mkdir(FOLDER, 0755);
        /* Twice: the first writing after a quiet time was seen to fail on the card */
        for (int turn = 0; turn < 2; turn++) {
            file = fopen(kept, "wb");
            if (!file) break;
            const bool whole = fwrite(picture->pixels, 1, bytes, file) == bytes;
            if (fclose(file) == 0 && whole) break;
            remove(kept);
        }
    } else {
        ESP_LOGW("art", "%s: %s", picture->source, received ? "not a picture that can be shown" : "not received");
    }
    return ok;
}

static void work(void *arg)
{
    for (int i = 0; i < s_count; i++) {
        if (s_pictures[i].state != WANTED) continue;
        s_pictures[i].state = make(&s_pictures[i]) ? READY : FAILED;
    }
    s_working = false;
    vTaskDelete(NULL);
}

/* ---- The interface ---- */

static void forget(lv_event_t *event)
{
    for (int i = 0; i < MOST_WAITING; i++) {
        if (s_waiting[i].image == lv_event_get_target_obj(event)) s_waiting[i].image = NULL;
    }
}

static void show(lv_obj_t *image, lv_obj_t *instead, picture_t *picture)
{
    lv_image_set_src(image, &picture->dsc);
    lv_obj_set_hidden(image, false);
    if (instead) lv_obj_set_hidden(instead, true);
}

static void watch(lv_timer_t *timer)
{
    bool wanted = false;
    for (int i = 0; i < s_count; i++) wanted |= s_pictures[i].state == WANTED;
    if (wanted && !s_working) {
        s_working = true;
        if (xTaskCreate(work, "art", 16384, NULL, 3, NULL) != pdPASS) s_working = false;
    }
    for (int i = 0; i < MOST_WAITING; i++) {
        if (!s_waiting[i].image || s_waiting[i].picture->state == WANTED) continue;
        if (s_waiting[i].picture->state == READY) show(s_waiting[i].image, s_waiting[i].instead, s_waiting[i].picture);
        s_waiting[i].image = NULL;
    }
}

static picture_t *want(const char *key, const char *source, int side)
{
    if (!s_pictures) s_pictures = heap_caps_calloc(MOST_PICTURES, sizeof(*s_pictures), MALLOC_CAP_SPIRAM);
    if (!s_pictures) return NULL;
    if (!s_watch) s_watch = lv_timer_create(watch, 200, NULL);
    if (!source || strlen(source) >= SOURCE) source = "";
    uint32_t hash = 2166136261u;                /* FNV-1a */
    for (const char *c = key; *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;
    for (int i = 0; i < s_count; i++) {
        picture_t *p = &s_pictures[i];
        if (p->key != hash || p->side != side) continue;
        if (p->state == FAILED && source[0]) {          /* asked again: tries again */
            strlcpy(p->source, source, sizeof(p->source));
            p->state = WANTED;
        }
        return p;
    }
    if (s_count >= MOST_PICTURES) return NULL;
    picture_t *p = &s_pictures[s_count];
    const size_t bytes = (size_t)side * side * sizeof(uint16_t);
    p->pixels = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    if (!p->pixels) return NULL;
    p->key = hash;
    p->side = side;
    p->state = WANTED;
    strlcpy(p->source, source, sizeof(p->source));
    p->dsc = (lv_image_dsc_t){
        .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = side, .h = side, .stride = side * sizeof(uint16_t) },
        .data_size = bytes, .data = (const uint8_t *)p->pixels,
    };
    s_count++;              /* last: the task may be going through them */
    return p;
}

void eos_ui_art_fetch(const char *key, const char *source, int side) { want(key, source, side); }

lv_obj_t *eos_ui_art(lv_obj_t *parent, const char *key, const char *source, int side, lv_obj_t *instead)
{
    lv_obj_t *image = lv_image_create(parent);
    lv_obj_set_size(image, side, side);
    lv_obj_set_hidden(image, true);
    picture_t *picture = want(key, source, side);
    if (!picture) return image;
    if (picture->state == READY) {
        show(image, instead, picture);
        return image;
    }
    for (int i = 0; i < MOST_WAITING; i++) {
        if (s_waiting[i].image) continue;
        s_waiting[i].image = image;
        s_waiting[i].instead = instead;
        s_waiting[i].picture = picture;
        lv_obj_add_event_cb(image, forget, LV_EVENT_DELETE, NULL);
        break;
    }
    return image;
}

int eos_ui_art_row_side(void) { return eos_ui_px(40); }

void eos_ui_art_button(lv_obj_t *button, const char *key, const char *source)
{
    const int side = eos_ui_art_row_side(), indent = side + eos_ui_px(8), line = lv_font_get_line_height(eos_ui_layout()->text);
    const int lines = (int)lv_obj_get_child_count(button) - 1;       /* after the icon */
    lv_obj_set_style_pad_ver(button, eos_ui_px(4), 0);
    lv_obj_set_style_min_height(button, side + eos_ui_px(8), 0);
    for (int i = 0; i < lines; i++) {
        lv_obj_t *label = lv_obj_get_child(button, 1 + i);
        lv_obj_set_width(label, eos_ui_list_width(lv_obj_get_parent(button)) - eos_ui_px(40) - indent);
        lv_obj_set_pos(label, indent, LV_MAX(0, (side - lines * line) / 2) + i * line);
    }
    lv_obj_t *icon = lv_obj_get_child(button, 0);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, eos_ui_px(10), 0);
    lv_obj_t *image = eos_ui_art(button, key, source, side, icon);
    lv_obj_align(image, LV_ALIGN_LEFT_MID, 0, 0);
}
