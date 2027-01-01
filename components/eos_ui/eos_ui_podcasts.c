/*
 * Podcasts: the feeds of podcasts.txt on the SD card, or else in /data, one "name | address" a line (without such a
 * file, a few public ones), then the latest episodes of the chosen one, played as they download by eos_player.
 * The feed is received by a task of its own and read as it arrives (eos_rss.c), not kept.
 * An episode left before its end is taken up there again: its position is kept with the settings.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_audio.h"
#include "eos_player.h"
#include "eos_rss.h"
#include "eos_stations.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MOST_FEEDS 60
#define KEEP_MS 10000       /* between two savings of the position */
#define NOT_WORTH 30        /* seconds: less than this starts from the beginning */
#define AGAIN 5             /* seconds heard again when taken up */

static const char *const s_built_in[] = {
    "La Science, CQFD | https://radiofrance-podcast.net/podcast09/podcast_423b51d8-3f44-4b9a-b906-e0d14bdf0516.xml | https://www.radiofrance.fr/pikapi/images/fb6bde0d-ad13-4c59-85ac-12c714d0bf49/1400x1400.jpg?1798823976774",
    "La Terre au carré | https://radiofrance-podcast.net/podcast09/podcast_5e238698-941a-4afc-8883-dbecfda89821.xml | https://www.radiofrance.fr/pikapi/images/786780d7-1273-4959-894c-52009150c1d2/1400x1400.jpg?1798811092897",
    "Le Cours de l'histoire | https://radiofrance-podcast.net/podcast09/podcast_c951e8a9-6121-4400-a3ef-5f9c958d36c3.xml | https://www.radiofrance.fr/pikapi/images/d8dd4d3d-0d36-4b42-acf1-e99d7b29be8e/1400x1400.jpg?1798787714506",
    "Les Odyssées | https://radiofrance-podcast.net/podcast09/podcast_c361798b-d6e3-4282-ba0a-ebb051b9e424.xml | https://www.radiofrance.fr/pikapi/images/2bab1da1-f313-4183-88f3-d31acfdb9079/1400x1400.jpg?1798799584624",
};

static eos_station_t *s_feeds;
static int s_count, s_chosen;
static eos_rss_t *s_episodes;               /* of s_chosen, once received */

/* Shared with the task: it owns s_incoming until it clears s_fetching */
static volatile bool s_fetching;
static eos_rss_t *s_incoming;
static char s_url[EOS_STATION_URL];
static int s_incoming_feed;
static volatile bool s_failed;
static bool s_waiting;                      /* for the feed of the screen */
static bool s_started;                      /* an episode, whose failure is then to be said */
static char s_episode[EOS_RSS_URL];         /* the address of the last one started here, empty once it was heard */
static uint32_t s_kept_at;

static lv_obj_t *s_title;                   /* only while a screen is shown */
static lv_timer_t *s_watch;

static void show_feeds(void);
static void show_episodes(void);

/* ---- The feeds ---- */

static void add(const char *line)
{
    if (s_count < MOST_FEEDS && eos_station_parse(line, &s_feeds[s_count])) s_count++;
}

static void read_list(void)
{
    if (!s_feeds) s_feeds = heap_caps_malloc(MOST_FEEDS * sizeof(*s_feeds), MALLOC_CAP_SPIRAM);
    s_count = 0;
    if (!s_feeds) return;
    FILE *file = fopen("/sd/podcasts.txt", "r");
    if (!file) file = fopen("/data/podcasts.txt", "r");
    if (file) {
        char line[600];
        while (fgets(line, sizeof(line), file)) add(line);
        fclose(file);
    }
    if (!s_count) {
        for (size_t i = 0; i < sizeof(s_built_in) / sizeof(s_built_in[0]); i++) add(s_built_in[i]);
    }
}

/* ---- Receiving a feed ---- */

static void fetch(void *arg)
{
    const esp_http_client_config_t config = {
        .url = s_url, .user_agent = "EspOS", .timeout_ms = 10000, .buffer_size = 4096, .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    char *data = malloc(2048);
    bool ok = client && data;
    for (int hop = 0; ok && hop < 5; hop++) {
        ok = esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0;
        if (!ok) break;
        const int status = esp_http_client_get_status_code(client);
        if (status == 200) break;
        ok = status >= 301 && status <= 308 && esp_http_client_set_redirection(client) == ESP_OK;
        esp_http_client_close(client);
    }
    if (ok) {
        int got;
        while ((got = esp_http_client_read(client, data, 2048)) > 0 && eos_rss_feed(s_incoming, data, got)) {}
    }
    if (client) esp_http_client_cleanup(client);
    free(data);
    s_failed = s_incoming->count == 0;
    s_fetching = false;
    vTaskDelete(NULL);
}

static void start_fetch(int feed)
{
    if (s_fetching) return;
    if (!s_incoming) s_incoming = heap_caps_malloc(sizeof(*s_incoming), MALLOC_CAP_SPIRAM);
    if (!s_incoming) return;
    eos_rss_start(s_incoming);
    strlcpy(s_url, s_feeds[feed].url, sizeof(s_url));
    s_incoming_feed = feed;
    s_failed = false;
    s_fetching = true;
    if (xTaskCreate(fetch, "rss", 10240, NULL, 4, NULL) != pdPASS) {
        s_fetching = false;
        s_failed = true;
    }
}

/* ---- Positions ---- */

/* The settings have short names: a hash of the address (FNV-1a) */
static void key_of(const char *url, char key[12])
{
    uint32_t hash = 2166136261u;
    for (; *url; url++) hash = (hash ^ (uint8_t)*url) * 16777619u;
    snprintf(key, 12, "ep%08x", (unsigned)hash);
}

static int position_of(const char *url)
{
    char key[12], text[12];
    key_of(url, key);
    return eos_config_get(key, text, sizeof(text)) == ESP_OK ? atoi(text) : 0;
}

/* Of the episode that plays, if it still does; forgotten once it was heard to its end */
static void keep_position(void)
{
    static eos_player_status_t status;      /* large: not on the stack */
    if (!s_episode[0]) return;
    eos_player_status(&status);
    if (strcmp(status.path, s_episode) != 0) return;
    char key[12], text[12];
    key_of(s_episode, key);
    if (status.ended) {
        eos_config_erase(key);
        s_episode[0] = 0;
    } else if (status.seconds >= NOT_WORTH) {
        snprintf(text, sizeof(text), "%d", status.seconds);
        eos_config_set(key, text);
    }
}

static void play_episode(const char *url, int from)
{
    strlcpy(s_episode, url, sizeof(s_episode));
    s_kept_at = lv_tick_get();
    s_started = eos_player_play_from(url, from) == ESP_OK;
}

/* ---- Screens ---- */

static void set_volume(int percent, bool keep)
{
    if (keep) eos_audio_set_volume(percent);
    else eos_audio_preview_volume(percent);
}

static void play_pause(lv_event_t *event)
{
    eos_player_status_t status;
    eos_player_status(&status);
    if (status.playing) eos_player_pause(!status.paused);
    keep_position();
}

static void stop(lv_event_t *event)
{
    keep_position();
    eos_player_stop();
}

static void from_start(lv_event_t *event)
{
    static eos_player_status_t status;
    eos_player_status(&status);
    if (!s_episode[0] || strcmp(status.path, s_episode) != 0) return;
    char key[12];
    key_of(s_episode, key);
    eos_config_erase(key);
    static char url[EOS_RSS_URL];
    strlcpy(url, s_episode, sizeof(url));
    play_episode(url, 0);
}

static void add_button(lv_obj_t *bar, const char *text, lv_event_cb_t clicked)
{
    lv_obj_t *button = lv_button_create(bar);
    lv_group_remove_obj(button);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, eos_ui_px(60), lv_pct(100));
    lv_obj_set_style_radius(button, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
}

/* A list above the controls of what plays. @return the list */
static lv_obj_t *build_page(lv_obj_t *content, const char *title)
{
    const int width = eos_ui_width(), total = lv_obj_get_style_height(content, 0), gap = eos_ui_px(6);
    const int line = lv_font_get_line_height(eos_ui_layout()->text);
    const int bar_height = line + eos_ui_px(44) + 3 * gap;
    lv_obj_set_scrollable(content, false);

    lv_obj_t *top = lv_obj_create(content);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, width, total - bar_height);

    lv_obj_t *bar = lv_obj_create(content);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, width, bar_height);
    lv_obj_set_pos(bar, 0, total - bar_height);
    lv_obj_set_scrollable(bar, false);
    s_title = lv_label_create(bar);
    lv_obj_set_width(s_title, width - 4 * gap);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, gap);
    lv_label_set_text(s_title, title);

    lv_obj_t *controls = lv_obj_create(bar);
    lv_obj_remove_style_all(controls);
    lv_obj_set_size(controls, width - 2 * gap, eos_ui_px(44));
    lv_obj_align(controls, LV_ALIGN_BOTTOM_MID, 0, -gap);
    lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(controls, gap, 0);
    lv_obj_set_scrollable(controls, false);
    add_button(controls, LV_SYMBOL_PREV, from_start);
    add_button(controls, LV_SYMBOL_PLAY " " LV_SYMBOL_PAUSE, play_pause);
    add_button(controls, LV_SYMBOL_STOP, stop);
    lv_obj_t *slider = eos_ui_slider(controls, LV_SYMBOL_VOLUME_MAX, 0, eos_audio_volume(), set_volume);
    lv_obj_set_width(slider, 0);
    lv_obj_set_flex_grow(slider, 1);
    return eos_ui_list(top);
}

static void feed_chosen(lv_event_t *event)
{
    s_chosen = (intptr_t)lv_event_get_user_data(event);
    free(s_episodes);
    s_episodes = NULL;
    s_waiting = true;
    start_fetch(s_chosen);
    show_episodes();
}

static void episode_chosen(lv_event_t *event)
{
    const int i = (intptr_t)lv_event_get_user_data(event);
    const char *url = s_episodes->episodes[i].url;
    keep_position();                        /* of the one that it replaces */
    const int from = position_of(url);
    play_episode(url, from > AGAIN ? from - AGAIN : 0);
    if (s_started && s_title) lv_label_set_text(s_title, s_episodes->episodes[i].title);
}

static void build_feeds(lv_obj_t *content)
{
    lv_obj_t *list = build_page(content, "");
    for (int i = 0; i < s_count; i++) {
        lv_obj_t *button = eos_ui_button(list, LV_SYMBOL_AUDIO, s_feeds[i].name, NULL, feed_chosen, (void *)(intptr_t)i);
        /* Without a picture in the list, that of the feed, once it was read */
        eos_ui_art_button(button, s_feeds[i].url, s_feeds[i].image);
    }
}

static void build_episodes(lv_obj_t *content)
{
    lv_obj_t *list = build_page(content, s_feeds[s_chosen].name);
    if (!s_episodes) {
        eos_ui_text(list, s_fetching || !s_failed ? TXT_PODCASTS_LOADING : TXT_PODCASTS_FAILED);
        return;
    }
    lv_obj_t *cover = lv_obj_create(list);
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_t *image = eos_ui_art(cover, s_feeds[s_chosen].url, s_feeds[s_chosen].image[0] ? s_feeds[s_chosen].image : s_episodes->image, eos_ui_px(120), NULL);
    lv_obj_align(image, LV_ALIGN_TOP_MID, 0, 0);
    for (int i = 0; i < s_episodes->count; i++) {
        const eos_episode_t *e = &s_episodes->episodes[i];
        char detail[96], resume[32] = "";
        const int from = position_of(e->url);
        if (from) snprintf(resume, sizeof(resume), "  -  " TXT_PODCASTS_RESUME " %d:%02d", from / 60, from % 60);
        /* "Sat, 19 Dec 2026 06:00:00 +0100": the day and the month are enough */
        snprintf(detail, sizeof(detail), "%.11s%s%s%s", e->date, e->duration[0] ? "  -  " : "", e->duration, resume);
        eos_ui_button(list, LV_SYMBOL_PLAY, e->title[0] ? e->title : e->url, detail, episode_chosen, (void *)(intptr_t)i);
    }
}

static void leave(void) { s_title = NULL; }

static void show_feeds(void)
{
    static const eos_screen_t screen = { .build = build_feeds, .back = eos_ui_home, .leave = leave };
    eos_ui_show(&screen);
}

static const eos_screen_t s_episodes_screen = { .build = build_episodes, .back = show_feeds, .leave = leave };

static void show_episodes(void) { eos_ui_show(&s_episodes_screen); }

/* The feed arrived, or failed: redraws the screen of the episodes, once */
static void watch(lv_timer_t *timer)
{
    static eos_player_status_t now;
    eos_player_status(&now);
    if (now.ended || lv_tick_elaps(s_kept_at) >= KEEP_MS) {
        s_kept_at = lv_tick_get();
        keep_position();
    }
    if (s_started && s_title) {
        eos_player_status_t status;
        eos_player_status(&status);
        if (!status.playing && status.error != ESP_OK) {
            lv_label_set_text(s_title, status.error == ESP_ERR_NOT_SUPPORTED ? TXT_RADIO_FORMAT : TXT_RADIO_LOST);
            s_started = false;
        }
    }
    if (!s_waiting || s_fetching || !s_incoming || eos_ui_current() != &s_episodes_screen) return;
    if (s_incoming_feed != s_chosen) {
        start_fetch(s_chosen);          /* another one was chosen while it was on its way */
        return;
    }
    s_waiting = false;
    if (!s_failed) {
        s_episodes = s_incoming;
        s_incoming = NULL;
        eos_ui_art_fetch(s_feeds[s_chosen].url, s_episodes->image, eos_ui_art_row_side());       /* for the list of shows */
    }
    show_episodes();
}

void eos_ui_podcasts(void)
{
    read_list();
    if (!s_watch) s_watch = lv_timer_create(watch, 200, NULL);
    show_feeds();
}
