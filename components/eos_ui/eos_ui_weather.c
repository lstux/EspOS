/*
 * The weather of a town: now, the next hours and six days, from Open-Meteo (open-meteo.com, no account). The town is
 * Lyon until another is chosen. The pictures of the sky are drawn, not stored.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_http.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define KEY "weather"
#define HOURS 8
#define DAYS 6
#define TOWNS 8
#define FRESH_MS (15 * 60 * 1000)

typedef enum { SKY_CLEAR, SKY_PARTLY, SKY_CLOUDY, SKY_FOG, SKY_DRIZZLE, SKY_RAIN, SKY_SNOW, SKY_STORM } sky_t;

typedef struct {
    float temperature, felt, wind;
    int humidity, code;
    bool day;
    struct { char time[6]; float temperature; int code; } hours[HOURS];
    struct { char date[11]; float low, high; int code, rain; } days[DAYS];
} forecast_t;

typedef struct { char name[96]; float latitude, longitude; } town_t;

static town_t s_town;
static forecast_t s_forecast;
static bool s_known, s_failed;
static uint32_t s_received_at;

/* One request at a time, by a task of its own: it owns s_url and s_answer until it clears s_busy */
static char s_url[420];
static uint8_t *s_answer;
static volatile bool s_busy;
static bool s_pending, s_searching;
static town_t *s_found;
static int s_found_count;
static lv_timer_t *s_watch;
static lv_obj_t *s_results;             /* the list of towns, while it is shown */

static void show(void);
static void show_town(void);
static void build(lv_obj_t *content);
static const eos_screen_t s_screen = { .build = build, .back = eos_ui_home };

/* ---- Receiving ---- */

static void fetch(void *arg)
{
    size_t size;
    if (eos_http_get(s_url, NULL, &s_answer, &size) != ESP_OK) s_answer = NULL;
    s_busy = false;
    vTaskDelete(NULL);
}

static bool start(const char *url)
{
    if (s_busy || s_pending) return false;
    strlcpy(s_url, url, sizeof(s_url));
    s_answer = NULL;
    s_busy = s_pending = true;
    if (xTaskCreate(fetch, "weather", 8192, NULL, 4, NULL) != pdPASS) s_busy = false;
    return true;
}

static void ask_forecast(void)
{
    static char url[420];
    snprintf(url, sizeof(url), "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,relative_humidity_2m,is_day"
             "&hourly=temperature_2m,weather_code&forecast_hours=%d"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=%d",
             s_town.latitude, s_town.longitude, HOURS, DAYS);
    s_searching = false;
    s_failed = false;
    start(url);
}

static double number(const cJSON *object, const char *name) { const cJSON *v = cJSON_GetObjectItem(object, name); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static double at(const cJSON *object, const char *name, int i) { const cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItem(object, name), i); return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static const char *text_at(const cJSON *object, const char *name, int i)
{
    const char *v = cJSON_GetStringValue(cJSON_GetArrayItem(cJSON_GetObjectItem(object, name), i));
    return v ? v : "";
}

static bool read_forecast(const cJSON *json)
{
    const cJSON *now = cJSON_GetObjectItem(json, "current"), *hours = cJSON_GetObjectItem(json, "hourly"), *days = cJSON_GetObjectItem(json, "daily");
    if (!now || !hours || !days) return false;
    forecast_t *f = &s_forecast;
    f->temperature = number(now, "temperature_2m");
    f->felt = number(now, "apparent_temperature");
    f->wind = number(now, "wind_speed_10m");
    f->humidity = (int)number(now, "relative_humidity_2m");
    f->code = (int)number(now, "weather_code");
    f->day = number(now, "is_day") != 0;
    for (int i = 0; i < HOURS; i++) {
        const char *time = text_at(hours, "time", i);           /* "2027-01-01T21:00" */
        strlcpy(f->hours[i].time, strlen(time) > 11 ? time + 11 : "", sizeof(f->hours[i].time));
        f->hours[i].temperature = at(hours, "temperature_2m", i);
        f->hours[i].code = (int)at(hours, "weather_code", i);
    }
    for (int i = 0; i < DAYS; i++) {
        strlcpy(f->days[i].date, text_at(days, "time", i), sizeof(f->days[i].date));
        f->days[i].low = at(days, "temperature_2m_min", i);
        f->days[i].high = at(days, "temperature_2m_max", i);
        f->days[i].code = (int)at(days, "weather_code", i);
        f->days[i].rain = (int)at(days, "precipitation_probability_max", i);
    }
    return true;
}

static void read_towns(const cJSON *json)
{
    if (!s_found) s_found = malloc(TOWNS * sizeof(*s_found));
    s_found_count = 0;
    const cJSON *list = cJSON_GetObjectItem(json, "results");
    for (int i = 0; s_found && i < cJSON_GetArraySize(list) && s_found_count < TOWNS; i++) {
        const cJSON *town = cJSON_GetArrayItem(list, i);
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(town, "name"));
        const char *region = cJSON_GetStringValue(cJSON_GetObjectItem(town, "admin1"));
        const char *country = cJSON_GetStringValue(cJSON_GetObjectItem(town, "country"));
        if (!name) continue;
        town_t *t = &s_found[s_found_count++];
        snprintf(t->name, sizeof(t->name), "%s%s%s%s%s", name, region ? ", " : "", region ? region : "", country ? ", " : "", country ? country : "");
        t->latitude = number(town, "latitude");
        t->longitude = number(town, "longitude");
    }
}

static void list_towns(void);

static void watch(lv_timer_t *timer)
{
    if (!s_pending || s_busy) return;
    s_pending = false;
    cJSON *json = s_answer ? cJSON_Parse((const char *)s_answer) : NULL;
    free(s_answer);
    s_answer = NULL;
    if (s_searching) {
        read_towns(json);
        if (s_results) {
            if (json) list_towns();
            else {
                lv_obj_clean(s_results);
                eos_ui_text(s_results, TXT_WEATHER_FAILED);
            }
        }
    } else {
        const bool ok = json && read_forecast(json);
        s_failed = !ok;
        if (ok) {
            s_known = true;
            s_received_at = lv_tick_get();
        }
        if (eos_ui_current() == &s_screen) show();
    }
    cJSON_Delete(json);
}

/* ---- The sky ---- */

static sky_t sky_of(int code)
{
    if (code >= 95) return SKY_STORM;
    if (code >= 85) return SKY_SNOW;
    if (code >= 80) return SKY_RAIN;
    if (code >= 71) return SKY_SNOW;
    if (code >= 61) return SKY_RAIN;
    if (code >= 51) return SKY_DRIZZLE;
    if (code >= 45) return SKY_FOG;
    if (code >= 3) return SKY_CLOUDY;
    return code >= 1 ? SKY_PARTLY : SKY_CLEAR;
}

static void disc(lv_layer_t *layer, int cx, int cy, int radius, lv_color_t color)
{
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = color;
    rect.radius = LV_RADIUS_CIRCLE;
    const lv_area_t area = { cx - radius, cy - radius, cx + radius, cy + radius };
    lv_draw_rect(layer, &rect, &area);
}

static void stroke(lv_layer_t *layer, int x1, int y1, int x2, int y2, int width, lv_color_t color)
{
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.width = width;
    line.round_start = line.round_end = true;
    line.p1 = (lv_point_precise_t){ x1, y1 };
    line.p2 = (lv_point_precise_t){ x2, y2 };
    lv_draw_line(layer, &line);
}

/* All in hundredths of the side of the square */
static void draw_sky(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_obj_t *object = lv_event_get_target_obj(event);
    const int value = (intptr_t)lv_event_get_user_data(event), code = value >> 1;
    const bool day = value & 1;
    lv_area_t a;
    lv_obj_get_coords(object, &a);
    const int s = lv_area_get_width(&a);
#define X(v) (a.x1 + (v) * s / 100)
#define Y(v) (a.y1 + (v) * s / 100)
#define L(v) LV_MAX(1, (v) * s / 100)
    const sky_t sky = sky_of(code);
    if (sky == SKY_CLEAR || sky == SKY_PARTLY) {
        const int cx = sky == SKY_CLEAR ? 50 : 38, cy = sky == SKY_CLEAR ? 50 : 36, r = sky == SKY_CLEAR ? 24 : 18;
        if (day) {
            const lv_color_t sun = lv_color_hex(0xffc93c);
            for (int angle = 0; angle < 360; angle += 45) {
                const int c = lv_trigo_sin(angle + 90), n = lv_trigo_sin(angle);
                stroke(layer, X(cx) + c * L(r + 7) / 32767, Y(cy) + n * L(r + 7) / 32767, X(cx) + c * L(r + 16) / 32767, Y(cy) + n * L(r + 16) / 32767, L(5), sun);
            }
            disc(layer, X(cx), Y(cy), L(r), sun);
        } else {                        /* a crescent: a disc with a bite of the background */
            disc(layer, X(cx), Y(cy), L(r), lv_color_hex(0xdfe6f5));
            disc(layer, X(cx + r / 2), Y(cy - r / 3), L(r - 3), EOS_COLOR_SURFACE);
        }
    }
    if (sky != SKY_CLEAR) {
        const lv_color_t cloud = lv_color_hex(sky == SKY_STORM ? 0x7d8794 : sky == SKY_RAIN ? 0x9aa7b8 : 0xcfd8e6);
        const int dy = sky == SKY_PARTLY ? 14 : sky >= SKY_DRIZZLE ? -10 : 0;
        disc(layer, X(34), Y(54 + dy), L(16), cloud);
        disc(layer, X(52), Y(45 + dy), L(22), cloud);
        disc(layer, X(70), Y(55 + dy), L(15), cloud);
        stroke(layer, X(34), Y(62 + dy), X(70), Y(62 + dy), L(18), cloud);
    }
    if (sky == SKY_FOG) {
        for (int i = 0; i < 3; i++) stroke(layer, X(22 + 6 * (i & 1)), Y(74 + 9 * i), X(74 + 6 * (i & 1)), Y(74 + 9 * i), L(5), lv_color_hex(0xb8c2d0));
    } else if (sky == SKY_RAIN || sky == SKY_DRIZZLE) {
        const lv_color_t water = lv_color_hex(0x4aa8ff);
        for (int i = 0; i < 4; i++) stroke(layer, X(32 + 12 * i), Y(70 + 4 * (i & 1)), X(28 + 12 * i), Y(70 + 4 * (i & 1) + (sky == SKY_RAIN ? 16 : 6)), L(5), water);
    } else if (sky == SKY_SNOW) {
        for (int i = 0; i < 5; i++) disc(layer, X(30 + 11 * i), Y(72 + 12 * (i & 1)), L(4), lv_color_white());
    } else if (sky == SKY_STORM) {
        const lv_color_t bolt = lv_color_hex(0xffd83c);
        stroke(layer, X(54), Y(58), X(42), Y(76), L(6), bolt);
        stroke(layer, X(42), Y(76), X(56), Y(74), L(6), bolt);
        stroke(layer, X(56), Y(74), X(46), Y(94), L(6), bolt);
    }
#undef X
#undef Y
#undef L
}

static lv_obj_t *add_sky(lv_obj_t *parent, int side, int code, bool day)
{
    lv_obj_t *object = lv_obj_create(parent);
    lv_obj_remove_style_all(object);
    lv_obj_set_size(object, side, side);
    lv_obj_add_event_cb(object, draw_sky, LV_EVENT_DRAW_MAIN_END, (void *)(intptr_t)(code << 1 | day));
    return object;
}

static const char *name_of_sky(int code)
{
    static const char *const names[] = { TXT_SKY_CLEAR, TXT_SKY_PARTLY, TXT_SKY_CLOUDY, TXT_SKY_FOG, TXT_SKY_DRIZZLE, TXT_SKY_RAIN, TXT_SKY_SNOW, TXT_SKY_STORM };
    return names[sky_of(code)];
}

/* ---- The weather ---- */

static lv_obj_t *add_box(lv_obj_t *parent, int width, int height, lv_flex_flow_t flow)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, width, height);
    lv_obj_set_flex_flow(box, flow);
    lv_obj_set_flex_align(box, flow == LV_FLEX_FLOW_ROW ? LV_FLEX_ALIGN_SPACE_BETWEEN : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(box, false);
    return box;
}

static lv_obj_t *add_card(lv_obj_t *parent, int width, int height)
{
    lv_obj_t *card = add_box(parent, width, height, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_radius(card, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(card, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_row(card, eos_ui_px(2), 0);
    return card;
}

static lv_obj_t *add_label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_label_set_text(label, text);
    return label;
}

static void degrees(char *out, size_t size, float value) { snprintf(out, size, "%d°", (int)(value < 0 ? value - 0.5f : value + 0.5f)); }

/* "2027-01-02" is "Sam" */
static const char *day_name(const char *date)
{
    static const char *const names[] = TXT_ALARM_DAYS;
    int year, month, day;
    if (sscanf(date, "%d-%d-%d", &year, &month, &day) != 3 || month < 1 || month > 12) return "";
    /* Sakamoto's way, Sunday being 0 */
    static const int shift[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    year -= month < 3;
    return names[((year + year / 4 - year / 100 + year / 400 + shift[month - 1] + day) % 7 + 6) % 7];
}

static void change_town(lv_event_t *event) { show_town(); }

static void update(lv_event_t *event)
{
    s_known = false;
    ask_forecast();
    show();
}

static void build(lv_obj_t *content)
{
    const lv_font_t *text = eos_ui_layout()->text, *title = eos_ui_layout()->title;
    const int gap = eos_ui_px(6), width = eos_ui_width() - 2 * gap;
    lv_obj_t *page = add_box(content, eos_ui_width(), lv_obj_get_style_height(content, 0), LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(page, true);
    lv_obj_set_style_pad_all(page, gap, 0);
    lv_obj_set_style_pad_row(page, gap, 0);

    lv_obj_t *head = add_box(page, width, eos_ui_px(34), LV_FLEX_FLOW_ROW);
    lv_obj_t *town = add_label(head, s_town.name, title, EOS_COLOR_TEXT);
    lv_obj_set_width(town, width * 3 / 5);
    lv_label_set_long_mode(town, LV_LABEL_LONG_DOT);
    lv_obj_set_height(town, lv_font_get_line_height(title));
    static const char *const actions[] = { LV_SYMBOL_REFRESH, TXT_WEATHER_TOWN };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *button = lv_button_create(head);
        lv_obj_set_height(button, lv_pct(100));
        lv_obj_set_style_bg_color(button, EOS_COLOR_SURFACE, 0);
        lv_obj_set_style_shadow_width(button, 0, 0);
        lv_obj_add_event_cb(button, i ? change_town : update, LV_EVENT_CLICKED, NULL);
        lv_obj_center(add_label(button, actions[i], text, EOS_COLOR_TEXT));
    }
    if (!s_known) {
        eos_ui_text(page, s_failed ? TXT_WEATHER_FAILED : TXT_WEATHER_LOADING);
        return;
    }
    const forecast_t *f = &s_forecast;
    char line[96], value[12], other[12];
    const int small = lv_font_get_line_height(text), clock = lv_font_get_line_height(eos_ui_layout()->clock);

    lv_obj_t *now = add_box(page, width, clock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(now, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(now, 4 * gap, 0);
    add_sky(now, clock, f->code, f->day);
    degrees(value, sizeof(value), f->temperature);
    add_label(now, value, eos_ui_layout()->clock, EOS_COLOR_TEXT);
    lv_obj_t *words = add_box(now, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(words, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    add_label(words, name_of_sky(f->code), title, EOS_COLOR_TEXT);
    degrees(value, sizeof(value), f->felt);
    snprintf(line, sizeof(line), TXT_WEATHER_FELT " %s  -  " TXT_WEATHER_WIND " %d km/h", value, (int)(f->wind + 0.5f));
    add_label(words, line, text, EOS_COLOR_MUTED);
    snprintf(line, sizeof(line), TXT_WEATHER_HUMIDITY " %d %%  -  Open-Meteo.com", f->humidity);
    add_label(words, line, text, EOS_COLOR_MUTED);

    /* What is left is shared between the hours and the days: their pictures take what the words don't */
    const int left = lv_obj_get_style_height(content, 0) - eos_ui_px(34) - clock - 5 * gap;
    const int hour_card = left * 44 / 100, day_card = left - hour_card, space = eos_ui_px(2);
    const int hour_sky = LV_CLAMP(24, hour_card - 2 * small - 4 * space, eos_ui_px(40));
    const int day_sky = LV_CLAMP(24, day_card - 3 * small - 5 * space, eos_ui_px(50));

    lv_obj_t *hours = add_box(page, width, hour_card, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < HOURS; i++) {
        lv_obj_t *card = add_card(hours, (width - (HOURS - 1) * gap) / HOURS, hour_card);
        add_label(card, f->hours[i].time, text, EOS_COLOR_MUTED);
        const int hour = atoi(f->hours[i].time);
        add_sky(card, hour_sky, f->hours[i].code, hour >= 7 && hour < 20);
        degrees(value, sizeof(value), f->hours[i].temperature);
        add_label(card, value, text, EOS_COLOR_TEXT);
    }

    lv_obj_t *days = add_box(page, width, day_card, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < DAYS; i++) {
        lv_obj_t *card = add_card(days, (width - (DAYS - 1) * gap) / DAYS, day_card);
        add_label(card, i ? day_name(f->days[i].date) : TXT_WEATHER_TODAY, text, EOS_COLOR_MUTED);
        add_sky(card, day_sky, f->days[i].code, true);
        degrees(value, sizeof(value), f->days[i].low);
        degrees(other, sizeof(other), f->days[i].high);
        snprintf(line, sizeof(line), "%s / %s", value, other);
        add_label(card, line, text, EOS_COLOR_TEXT);
        snprintf(line, sizeof(line), TXT_WEATHER_RAIN " %d %%", f->days[i].rain);
        add_label(card, line, text, f->days[i].rain >= 50 ? lv_color_hex(0x4aa8ff) : EOS_COLOR_MUTED);
    }
}

static void show(void) { eos_ui_show(&s_screen); }

/* ---- The town ---- */

static void keep_town(void)
{
    char text[160];
    snprintf(text, sizeof(text), "%.4f %.4f %s", s_town.latitude, s_town.longitude, s_town.name);
    eos_config_set(KEY, text);
}

static void load_town(void)
{
    char text[160];
    int used = 0;
    if (eos_config_get(KEY, text, sizeof(text)) == ESP_OK && sscanf(text, "%f %f %n", &s_town.latitude, &s_town.longitude, &used) == 2 && used) {
        strlcpy(s_town.name, text + used, sizeof(s_town.name));
        return;
    }
    s_town = (town_t){ "Lyon", 45.7640f, 4.8357f };
}

static void town_chosen(lv_event_t *event)
{
    s_town = s_found[(intptr_t)lv_event_get_user_data(event)];
    keep_town();
    s_known = false;
    ask_forecast();
    show();
}

static void list_towns(void)
{
    lv_obj_clean(s_results);
    if (!s_found_count) eos_ui_text(s_results, TXT_WEATHER_NONE);
    for (int i = 0; i < s_found_count; i++) eos_ui_button(s_results, LV_SYMBOL_GPS, s_found[i].name, NULL, town_chosen, (void *)(intptr_t)i);
}

static void search(const char *typed)
{
    static char url[420];
    if (!typed[0] || !s_results || s_busy || s_pending) return;
    int at = snprintf(url, sizeof(url), "https://geocoding-api.open-meteo.com/v1/search?count=%d&language=" TXT_WEATHER_LANGUAGE "&name=", TOWNS);
    for (const unsigned char *c = (const unsigned char *)typed; *c && at < (int)sizeof(url) - 4; c++) {
        if (isalnum(*c) || *c == '-') url[at++] = *c;
        else at += snprintf(url + at, sizeof(url) - at, "%%%02X", *c);
    }
    url[at] = '\0';
    lv_obj_clean(s_results);
    eos_ui_text(s_results, TXT_WEATHER_LOADING);
    s_searching = true;
    start(url);
}

static void build_town(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    lv_obj_t *field = eos_ui_text_field(list, TXT_WEATHER_TYPE, search);
    lv_obj_set_width(field, lv_pct(100));
    s_results = lv_obj_create(list);
    lv_obj_remove_style_all(s_results);
    lv_obj_set_size(s_results, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_results, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_results, eos_ui_px(6), 0);
}

static void leave_town(void) { s_results = NULL; }

static void show_town(void)
{
    static const eos_screen_t screen = { .title = TXT_WEATHER_TOWN, .build = build_town, .back = show, .leave = leave_town };
    eos_ui_show(&screen);
}

void eos_ui_weather(void)
{
    if (!s_watch) s_watch = lv_timer_create(watch, 200, NULL);
    load_town();
    if (!s_known || lv_tick_elaps(s_received_at) > FRESH_MS) ask_forecast();
    show();
}
