/*
 * Podcasts: the feeds of podcasts.txt on the SD card, or else in /data, one "name | address" a line (without such a
 * file, a few public ones), then the latest episodes of the chosen one, played as they download by eos_player.
 * The feed is received by a task of its own and read as it arrives (eos_rss.c), not kept.
 * An episode left before its end is taken up there again: its position is kept with the settings.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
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
static char s_name[EOS_RSS_TITLE];          /* of that episode */
static char s_episode[EOS_RSS_URL];         /* the address of the last one started here, empty once it was heard */
static uint32_t s_kept_at;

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

/* The episode of the list that was started last, or -1 */
static int current(void)
{
    for (int i = 0; s_episodes && i < s_episodes->count; i++) {
        if (strcmp(s_episodes->episodes[i].url, s_episode) == 0) return i;
    }
    return -1;
}

static void play(const char *url, const char *name, int from);

static const char *title(void) { return s_name; }

static void play_entry(int i)
{
    const char *url = s_episodes->episodes[i].url;
    keep_position();                        /* of the one that it replaces */
    const int from = position_of(url);
    play(url, s_episodes->episodes[i].title, from > AGAIN ? from - AGAIN : 0);
}

/* Back starts the episode over, forward goes to the next of the list, the same takes it up */
static void step(int by)
{
    static char url[EOS_RSS_URL];
    strlcpy(url, s_episode, sizeof(url));
    if (by < 0 && url[0]) {
        char key[12];
        key_of(url, key);
        eos_config_erase(key);
        play(url, s_name, 0);
    } else if (by == 0 && url[0]) {
        const int from = position_of(url);
        play(url, s_name, from > AGAIN ? from - AGAIN : 0);
    } else if (by > 0) {
        const int i = current();
        if (i >= 0 && i + 1 < s_episodes->count) play_entry(i + 1);
    }
}

static void tick(void)
{
    static eos_player_status_t now;
    eos_player_status(&now);
    if (now.ended || lv_tick_elaps(s_kept_at) >= KEEP_MS) {
        s_kept_at = lv_tick_get();
        keep_position();
    }
}

static const eos_media_source_t s_source = { .title = title, .step = step, .tick = tick, .stopping = keep_position };

static void play(const char *url, const char *name, int from)
{
    static char kept[EOS_RSS_TITLE];
    strlcpy(kept, name, sizeof(kept));      /* it may be s_name itself */
    strlcpy(s_name, kept, sizeof(s_name));
    if (url != s_episode) strlcpy(s_episode, url, sizeof(s_episode));
    s_kept_at = lv_tick_get();
    eos_player_play_from(s_episode, from);
    eos_ui_media_playing(&s_source, s_episode);
}

/* ---- Screens ---- */

static void feed_chosen(lv_event_t *event)
{
    s_chosen = (intptr_t)lv_event_get_user_data(event);
    free(s_episodes);
    s_episodes = NULL;
    s_waiting = true;
    start_fetch(s_chosen);
    show_episodes();
}

static void episode_chosen(lv_event_t *event) { play_entry((intptr_t)lv_event_get_user_data(event)); }

static void build_feeds(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_media_page(content, EOS_MEDIA_PODCASTS);
    for (int i = 0; i < s_count; i++) {
        lv_obj_t *button = eos_ui_button(list, LV_SYMBOL_AUDIO, s_feeds[i].name, NULL, feed_chosen, (void *)(intptr_t)i);
        /* Without a picture in the list, that of the feed, once it was read */
        eos_ui_art_button(button, s_feeds[i].url, s_feeds[i].image);
    }
}

static void build_episodes(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_media_page(content, EOS_MEDIA_PODCASTS);
    eos_ui_text(list, s_feeds[s_chosen].name);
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

static void show_feeds(void)
{
    static const eos_screen_t screen = { .build = build_feeds, .back = eos_ui_home, .leave = eos_ui_media_leave };
    eos_ui_show(&screen);
}

static const eos_screen_t s_episodes_screen = { .build = build_episodes, .back = show_feeds, .leave = eos_ui_media_leave };

static void show_episodes(void) { eos_ui_show(&s_episodes_screen); }

/* The feed arrived, or failed: redraws the screen of the episodes, once */
static void watch(lv_timer_t *timer)
{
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
