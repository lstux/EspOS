/*
 * The weather of a town: now, the next hours and six days, from Open-Meteo (open-meteo.com, no account). The town is
 * Lyon until another is chosen. The pictures of the sky are drawn, not stored. An app of the store, for the large
 * displays: its screen is made with LVGL, and the network is worked by its own task, the display going on meanwhile.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eos_app.h"
#include "eos_http.h"
#include "eos_input.h"
#include "eos_lv.h"
#include "cJSON.h"

/* In the language of the system */
#define T(english, french) (strcmp(eos_language(), "fr") ? (english) : (french))
#define PX(length) ((length) * 8 / 5)
#define INK lv_color_white()
#define MUTED lv_color_hex(0x93a8a2)
#define SURFACE lv_color_hex(0x25332f)
#define PAPER lv_color_hex(0x121c19)

#define KEY "weather"
#define HOURS 8
#define DAYS 6
#define TOWNS 6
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

static town_t s_town, s_found[TOWNS];
static forecast_t s_forecast;
static bool s_known, s_failed;
static int s_found_count;

/* What the callbacks ask of the main loop, which works the network */
typedef enum { NOTHING, FORECAST, SEARCH, SHOW, TOWN_SCREEN, QUIT } wanted_t;
static volatile wanted_t s_wanted;
static char s_typed[64];
static lv_obj_t *s_screen, *s_results, *s_keyboard;     /* s_results only on the screen of the towns */

static void show(void);

static void forecast_url(char *url, size_t size)
{
    snprintf(url, size, "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,relative_humidity_2m,is_day"
             "&hourly=temperature_2m,weather_code&forecast_hours=%d"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&timezone=auto&forecast_days=%d",
             (double)s_town.latitude, (double)s_town.longitude, HOURS, DAYS);
}

/* @return what was received, to cJSON_Delete(), or NULL */
static cJSON *receive(const char *url)
{
    uint8_t *data = NULL;
    size_t size;
    if (eos_http_get(url, NULL, &data, &size) != ESP_OK) return NULL;
    cJSON *json = cJSON_Parse((const char *)data);
    free(data);
    return json;
}

static double number(const cJSON *object, const char *name) { const cJSON *v = cJSON_GetObjectItem(object, name); return v ? cJSON_GetNumberValue(v) : 0; }
static double at(const cJSON *object, const char *name, int i) { const cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItem(object, name), i); return v ? cJSON_GetNumberValue(v) : 0; }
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
    s_found_count = 0;
    const cJSON *list = cJSON_GetObjectItem(json, "results");
    for (int i = 0; i < cJSON_GetArraySize(list) && s_found_count < TOWNS; i++) {
        const cJSON *town = cJSON_GetArrayItem(list, i);
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(town, "name"));
        const char *region = cJSON_GetStringValue(cJSON_GetObjectItem(town, "admin1"));
        const char *country = cJSON_GetStringValue(cJSON_GetObjectItem(town, "country"));
        if (!name) continue;
        town_t *found = &s_found[s_found_count++];
        snprintf(found->name, sizeof(found->name), "%s%s%s%s%s", name, region ? ", " : "", region ? region : "", country ? ", " : "", country ? country : "");
        found->latitude = number(town, "latitude");
        found->longitude = number(town, "longitude");
    }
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
            disc(layer, X(cx + r / 2), Y(cy - r / 3), L(r - 3), SURFACE);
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
    static const char *const names[][2] = {
        { "Clear", "Dégagé" }, { "Partly cloudy", "Quelques nuages" }, { "Cloudy", "Couvert" }, { "Fog", "Brouillard" },
        { "Drizzle", "Bruine" }, { "Rain", "Pluie" }, { "Snow", "Neige" }, { "Thunderstorm", "Orage" },
    };
    return names[sky_of(code)][strcmp(eos_language(), "fr") == 0];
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
    lv_obj_set_clickable(box, false);
    return box;
}

static lv_obj_t *add_card(lv_obj_t *parent, int width, int height)
{
    lv_obj_t *card = add_box(parent, width, height, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_radius(card, PX(12), 0);
    lv_obj_set_style_bg_color(card, SURFACE, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_row(card, PX(2), 0);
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
    static const char *const names[][2] = {
        { "Mon", "Lun" }, { "Tue", "Mar" }, { "Wed", "Mer" }, { "Thu", "Jeu" }, { "Fri", "Ven" }, { "Sat", "Sam" }, { "Sun", "Dim" },
    };
    int year, month, day;
    if (sscanf(date, "%d-%d-%d", &year, &month, &day) != 3 || month < 1 || month > 12) return "";
    /* Sakamoto's way, Sunday being 0 */
    static const int shift[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    year -= month < 3;
    return names[((year + year / 4 - year / 100 + year / 400 + shift[month - 1] + day) % 7 + 6) % 7][strcmp(eos_language(), "fr") == 0];
}

static void change_town(lv_event_t *event) { s_wanted = TOWN_SCREEN; }
static void update(lv_event_t *event) { s_known = false; s_wanted = FORECAST; }
static void quit(lv_event_t *event) { s_wanted = QUIT; }

static lv_obj_t *add_button(lv_obj_t *parent, const char *text, lv_event_cb_t clicked, int data)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_style_bg_color(button, SURFACE, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)data);
    lv_obj_center(add_label(button, text, eos_lv_font(EOS_LV_TEXT), INK));
    return button;
}

/* The page, empty: a column that fills the screen */
static lv_obj_t *add_page(void)
{
    lv_obj_clean(s_screen);
    s_results = s_keyboard = NULL;
    lv_obj_t *page = add_box(s_screen, lv_obj_get_width(s_screen), lv_obj_get_height(s_screen), LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(page, PX(6), 0);
    lv_obj_set_style_pad_row(page, PX(6), 0);
    return page;
}

static lv_obj_t *add_head(lv_obj_t *page, const char *title, int width)
{
    lv_obj_t *head = add_box(page, width, PX(34), LV_FLEX_FLOW_ROW);
    lv_obj_t *name = add_label(head, title, eos_lv_font(EOS_LV_TEXT), INK);
    lv_obj_set_width(name, width / 2);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(eos_lv_font(EOS_LV_TEXT)));
    return head;
}

static void show(void)
{
    const lv_font_t *text = eos_lv_font(EOS_LV_TEXT), *title = eos_lv_font(EOS_LV_TEXT);
    const int gap = PX(6), width = lv_obj_get_width(s_screen) - 2 * gap, total = lv_obj_get_height(s_screen) - 2 * gap;
    lv_obj_t *page = add_page();
    lv_obj_t *head = add_head(page, s_town.name, width);
    add_button(head, LV_SYMBOL_REFRESH, update, 0);
    add_button(head, T("Change town", "Changer de ville"), change_town, 0);
    add_button(head, T("Quit", "Quitter"), quit, 0);
    if (!s_known) {
        add_label(page, s_failed ? T("The weather could not be read. Check the Wi-Fi.", "La météo n'a pas pu être lue. Vérifiez le Wi-Fi.")
                                 : T("Loading...", "Chargement..."), text, MUTED);
        return;
    }
    const forecast_t *f = &s_forecast;
    char line[96], value[12], other[12];
    const int small = lv_font_get_line_height(text), clock = lv_font_get_line_height(eos_lv_font(EOS_LV_CLOCK));

    lv_obj_t *now = add_box(page, width, clock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(now, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(now, 4 * gap, 0);
    add_sky(now, clock, f->code, f->day);
    degrees(value, sizeof(value), f->temperature);
    add_label(now, value, eos_lv_font(EOS_LV_CLOCK), INK);
    lv_obj_t *words = add_box(now, LV_SIZE_CONTENT, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(words, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    add_label(words, name_of_sky(f->code), title, INK);
    degrees(value, sizeof(value), f->felt);
    snprintf(line, sizeof(line), "%s %s  -  %s %d km/h", T("Feels like", "Ressenti"), value, T("Wind", "Vent"), (int)(f->wind + 0.5f));
    add_label(words, line, text, MUTED);
    snprintf(line, sizeof(line), "%s %d %%  -  Open-Meteo.com", T("Humidity", "Humidité"), f->humidity);
    add_label(words, line, text, MUTED);

    /* What is left is shared between the hours and the days: their pictures take what the words don't */
    const int left = total - PX(34) - clock - 3 * gap;
    const int hour_card = left * 44 / 100, day_card = left - hour_card, space = PX(2);
    const int hour_sky = LV_CLAMP(24, hour_card - 2 * small - 4 * space, PX(40));
    const int day_sky = LV_CLAMP(24, day_card - 3 * small - 5 * space, PX(50));

    lv_obj_t *hours = add_box(page, width, hour_card, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < HOURS; i++) {
        lv_obj_t *card = add_card(hours, (width - (HOURS - 1) * gap) / HOURS, hour_card);
        add_label(card, f->hours[i].time, text, MUTED);
        const int hour = atoi(f->hours[i].time);
        add_sky(card, hour_sky, f->hours[i].code, hour >= 7 && hour < 20);
        degrees(value, sizeof(value), f->hours[i].temperature);
        add_label(card, value, text, INK);
    }

    lv_obj_t *days = add_box(page, width, day_card, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < DAYS; i++) {
        lv_obj_t *card = add_card(days, (width - (DAYS - 1) * gap) / DAYS, day_card);
        add_label(card, i ? day_name(f->days[i].date) : T("Today", "Auj."), text, MUTED);
        add_sky(card, day_sky, f->days[i].code, true);
        degrees(value, sizeof(value), f->days[i].low);
        degrees(other, sizeof(other), f->days[i].high);
        snprintf(line, sizeof(line), "%s / %s", value, other);
        add_label(card, line, text, INK);
        snprintf(line, sizeof(line), "%s %d %%", T("Rain", "Pluie"), f->days[i].rain);
        add_label(card, line, text, f->days[i].rain >= 50 ? lv_color_hex(0x4aa8ff) : MUTED);
    }
}


/* ---- The town ---- */

static void keep_town(void)
{
    char text[160];
    snprintf(text, sizeof(text), "%.4f %.4f %s", (double)s_town.latitude, (double)s_town.longitude, s_town.name);
    eos_config_set(KEY, text);
}

/* The setting that the system's weather screen used */
static void load_town(void)
{
    char text[160];
    int used = 0;
    if (eos_config_get(KEY, text, sizeof(text)) == ESP_OK && sscanf(text, "%f %f %n", &s_town.latitude, &s_town.longitude, &used) == 2 && used) {
        snprintf(s_town.name, sizeof(s_town.name), "%s", text + used);
        return;
    }
    s_town = (town_t){ "Lyon", 45.7640f, 4.8357f };
}

static void town_chosen(lv_event_t *event)
{
    s_town = s_found[(intptr_t)lv_event_get_user_data(event)];
    keep_town();
    s_known = false;
    s_wanted = FORECAST;
}

static void back(lv_event_t *event) { s_wanted = SHOW; }

static void list_towns(bool failed)
{
    lv_obj_clean(s_results);
    if (failed) add_label(s_results, T("No answer. Check the Wi-Fi.", "Pas de réponse. Vérifiez le Wi-Fi."), eos_lv_font(EOS_LV_TEXT), MUTED);
    else if (!s_found_count) add_label(s_results, T("No town of that name", "Aucune ville de ce nom"), eos_lv_font(EOS_LV_TEXT), MUTED);
    for (int i = 0; i < s_found_count; i++) lv_obj_set_width(add_button(s_results, s_found[i].name, town_chosen, i), lv_pct(100));
}

static void typed(lv_event_t *event)
{
    lv_obj_t *field = lv_event_get_user_data(event);
    snprintf(s_typed, sizeof(s_typed), "%s", lv_textarea_get_text(field));
    if (s_keyboard) lv_obj_set_hidden(s_keyboard, true);        /* room for the towns */
    s_wanted = SEARCH;
}

static void field_touched(lv_event_t *event)
{
    if (s_keyboard) lv_obj_set_hidden(s_keyboard, false);
}

static void show_towns(void)
{
    const int width = lv_obj_get_width(s_screen) - 2 * PX(6);
    lv_obj_t *page = add_page();
    add_button(add_head(page, T("Change town", "Changer de ville"), width), T("Back", "Retour"), back, 0);
    lv_obj_t *field = lv_textarea_create(page);
    lv_obj_set_width(field, width);
    lv_textarea_set_one_line(field, true);
    lv_textarea_set_placeholder_text(field, T("Name of the town", "Nom de la ville"));
    s_results = add_box(page, width, LV_SIZE_CONTENT, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_results, PX(4), 0);
    s_keyboard = eos_lv_keyboard(field);
    if (!s_keyboard) return;
    lv_obj_add_event_cb(s_keyboard, typed, LV_EVENT_READY, field);
    lv_obj_add_event_cb(field, field_touched, LV_EVENT_CLICKED, NULL);
}

static void search_url(char *url, size_t size)
{
    int at = snprintf(url, size, "https://geocoding-api.open-meteo.com/v1/search?count=%d&language=%s&name=", TOWNS, eos_language());
    for (const unsigned char *c = (const unsigned char *)s_typed; *c && at < (int)size - 4; c++) {
        if ((*c < 0x80) && ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-')) url[at++] = (char)*c;
        else at += snprintf(url + at, size - at, "%%%02X", *c);
    }
    url[at] = '\0';
}

static int weather_main(int argc, char **argv)
{
    s_screen = eos_lv_begin();
    if (!s_screen) {
        printf("weather: this board cannot lend LVGL to apps\n");
        return 1;
    }
    load_town();
    s_known = s_failed = false;
    eos_display_lock();
    lv_obj_set_style_bg_color(s_screen, PAPER, 0);
    lv_obj_set_style_text_font(s_screen, eos_lv_font(EOS_LV_TEXT), 0);
    lv_obj_set_scrollable(s_screen, false);
    lv_obj_update_layout(s_screen);
    show();
    eos_display_unlock();
    s_wanted = FORECAST;
    static char url[420];
    uint32_t received = 0;
    for (;;) {
        eos_key_t key;
        if (eos_key_read(&key, 50) && key == EOS_KEY_BACK) s_wanted = s_results ? SHOW : QUIT;
        wanted_t wanted = s_wanted;
        s_wanted = NOTHING;
        if (wanted == NOTHING && s_known && !s_results && lv_tick_elaps(received) > FRESH_MS) wanted = FORECAST;
        if (wanted == QUIT) break;
        if (wanted == SHOW) {
            eos_display_lock();
            show();
            eos_display_unlock();
        } else if (wanted == TOWN_SCREEN) {
            eos_display_lock();
            show_towns();
            eos_display_unlock();
        } else if (wanted == FORECAST) {
            eos_display_lock();
            show();             /* "Loading" when nothing is known yet */
            eos_display_unlock();
            forecast_url(url, sizeof(url));
            cJSON *json = receive(url);
            const bool ok = json && read_forecast(json);
            cJSON_Delete(json);
            s_failed = !ok;
            s_known |= ok;
            received = lv_tick_get();
            eos_display_lock();
            show();
            eos_display_unlock();
        } else if (wanted == SEARCH && s_typed[0]) {
            search_url(url, sizeof(url));
            cJSON *json = receive(url);
            if (json) read_towns(json);
            else s_found_count = 0;
            eos_display_lock();
            if (s_results) list_towns(!json);
            eos_display_unlock();
            cJSON_Delete(json);
        }
    }
    eos_lv_end();
    return 0;
}

EOS_APP(weather_main)
