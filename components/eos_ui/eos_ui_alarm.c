/*
 * The alarm clock: one alarm, on the days that are chosen, with a station, a file of the card or beeps. Watched from
 * the start of the interface, whatever the screen or the app; it rings over them, louder little by little. Also the
 * "alarm" command.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_alarm.h"
#include "eos.h"
#include "eos_audio.h"
#include "eos_display.h"
#include "eos_player.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_console.h"

#define KEY "alarm"
#define BEEPS "/data/alarm.wav"
#define SNOOZE_S (9 * 60)
#define RAMP_S 40               /* to reach the volume */
#define GIVE_UP_S (15 * 60)     /* nobody there */
#define SILENT_S 12             /* a station that gives nothing: the beeps instead */

static eos_alarm_t s_alarm;
static lv_obj_t *s_ringing;     /* over everything, while it rings */
static time_t s_since, s_again;
static int s_volume_before, s_silent;
static bool s_beeping;
static int s_rang = -1;         /* the minute of the day that already rang */

static void keep(void)
{
    char text[EOS_ALARM_SOURCE + 40];
    eos_alarm_format(&s_alarm, text, sizeof(text));
    eos_config_set(KEY, text);
}

static void load(void)
{
    char text[EOS_ALARM_SOURCE + 40];
    eos_alarm_parse(eos_config_get(KEY, text, sizeof(text)) == ESP_OK ? text : "", &s_alarm);
}

/* ---- Ringing ---- */

/* Four short notes then a rest, in a file, as the player plays files */
static bool make_beeps(void)
{
    FILE *file = fopen(BEEPS, "rb");
    if (file) {
        fclose(file);
        return true;
    }
    file = fopen(BEEPS, "wb");
    if (!file) return false;
    const uint32_t rate = 16000, frames = rate * 2, bytes = frames * 2;
    const uint8_t header[44] = {
        'R', 'I', 'F', 'F', (bytes + 36) & 0xFF, ((bytes + 36) >> 8) & 0xFF, ((bytes + 36) >> 16) & 0xFF, 0,
        'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0, rate & 0xFF, rate >> 8, 0, 0,
        (rate * 2) & 0xFF, ((rate * 2) >> 8) & 0xFF, 0, 0, 2, 0, 16, 0,
        'd', 'a', 't', 'a', bytes & 0xFF, (bytes >> 8) & 0xFF, (bytes >> 16) & 0xFF, 0,
    };
    bool ok = fwrite(header, 1, sizeof(header), file) == sizeof(header);
    static int16_t part[800];           /* 50 ms */
    for (uint32_t at = 0; ok && at < frames; at += 800) {
        const uint32_t slot = at / 1600;                /* 100 ms each: note, rest, four times */
        const bool note = slot < 8 && !(slot & 1);
        for (int i = 0; i < 800; i++) {
            const int in = (at + i) % 1600;
            const float edge = in < 80 ? in / 80.0f : in > 1520 ? (1600 - in) / 80.0f : 1.0f;
            part[i] = note ? (int16_t)(sinf(6.2831853f * 1320 * (at + i) / rate) * 16000 * edge) : 0;
        }
        ok = fwrite(part, 2, 800, file) == 800;
    }
    if (fclose(file) != 0) ok = false;
    if (!ok) remove(BEEPS);
    return ok;
}

static void sound(void)
{
    s_beeping = !s_alarm.source[0] || s_beeping;
    if (s_beeping) {
        if (make_beeps()) eos_player_play(BEEPS);
    } else if (eos_player_play(s_alarm.source) != ESP_OK) {
        s_beeping = true;
        sound();
    }
}

static void quiet(void)
{
    eos_player_stop();
    eos_audio_preview_volume(s_volume_before);
    if (s_ringing) lv_obj_delete_async(s_ringing);
    s_ringing = NULL;
}

static void stop_ringing(lv_event_t *event) { quiet(); }

static void snooze(lv_event_t *event)
{
    quiet();
    s_again = time(NULL) + SNOOZE_S;
}

static lv_obj_t *big_button(lv_obj_t *parent, const char *text, lv_color_t color, lv_event_cb_t clicked)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_group_remove_obj(button);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, eos_ui_width() * 2 / 5, eos_ui_px(70));
    lv_obj_set_style_radius(button, eos_ui_px(16), 0);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_style_text_font(label, eos_ui_layout()->title, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

static void ring(void)
{
    if (s_ringing) return;
    s_again = 0;
    s_since = time(NULL);
    s_silent = 0;
    s_beeping = false;
    s_volume_before = eos_audio_volume();
    eos_audio_preview_volume(s_alarm.volume / 5);
    s_ringing = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_ringing);
    lv_obj_set_size(s_ringing, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_ringing, lv_color_hex(0x101a33), 0);
    lv_obj_set_style_bg_opa(s_ringing, LV_OPA_COVER, 0);
    lv_obj_set_clickable(s_ringing, true);          /* nothing behind can be touched */
    lv_obj_set_scrollable(s_ringing, false);
    lv_obj_t *label = lv_label_create(s_ringing);
    lv_obj_set_style_text_font(label, eos_ui_layout()->clock, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    char clock[8];
    if (!eos_ui_time(clock, sizeof(clock), "%H:%M")) clock[0] = '\0';
    lv_label_set_text(label, clock);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, eos_ui_px(60));
    lv_obj_align(big_button(s_ringing, TXT_ALARM_SNOOZE, lv_color_hex(0x3a5a8c), snooze), LV_ALIGN_BOTTOM_LEFT, eos_ui_width() / 15, -eos_ui_px(50));
    lv_obj_align(big_button(s_ringing, TXT_ALARM_STOP, lv_color_hex(0xc2553d), stop_ringing), LV_ALIGN_BOTTOM_RIGHT, -eos_ui_width() / 15, -eos_ui_px(50));
    sound();
}

/* Each second, from the start of the interface */
static void watch(lv_timer_t *timer)
{
    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    if (s_ringing) {
        const int passed = (int)(now - s_since);
        if (passed >= GIVE_UP_S) {
            quiet();
            return;
        }
        const int least = s_alarm.volume / 5;
        eos_audio_preview_volume(passed >= RAMP_S ? s_alarm.volume : least + (s_alarm.volume - least) * passed / RAMP_S);
        static eos_player_status_t status;
        eos_player_status(&status);
        s_silent = status.playing && status.rate && !status.buffering ? 0 : s_silent + 1;
        if (!status.playing) sound();       /* over and over; a station that failed is tried again */
        if (s_silent >= SILENT_S && !s_beeping) {
            s_beeping = true;
            sound();
        }
        return;
    }
    if (local.tm_year < 125) return;        /* the clock isn't set */
    const int minute = local.tm_yday * 1440 + local.tm_hour * 60 + local.tm_min;
    if (s_again && now >= s_again) {
        ring();
    } else if (eos_alarm_due(&s_alarm, &local) && minute != s_rang) {
        s_rang = minute;
        if (!s_alarm.days) {                /* once */
            s_alarm.on = false;
            keep();
        }
        ring();
    }
}

/* ---- Screen ---- */

static lv_obj_t *s_time, *s_next;
static lv_obj_t *s_days[7], *s_on_label;

static void show(void);

static void refresh(void)
{
    if (!s_time) return;
    lv_label_set_text_fmt(s_time, "%02d:%02d", s_alarm.hour, s_alarm.minute);
    for (int i = 0; i < 7; i++) {
        const bool chosen = s_alarm.days & 1u << i;
        lv_obj_set_style_bg_color(s_days[i], chosen ? EOS_COLOR_ACCENT : EOS_COLOR_SURFACE, 0);
        lv_obj_set_style_text_color(s_days[i], chosen ? EOS_COLOR_ON_ACCENT : EOS_COLOR_TEXT, 0);
    }
    lv_label_set_text(s_on_label, s_alarm.on ? TXT_ALARM_ON : TXT_ALARM_OFF);
    lv_obj_set_style_bg_color(lv_obj_get_parent(s_on_label), s_alarm.on ? lv_color_hex(0x2c8f5a) : EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_text_color(s_on_label, s_alarm.on ? lv_color_white() : EOS_COLOR_TEXT, 0);
    const time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    const int wait = eos_alarm_wait(&s_alarm, &local);
    if (local.tm_year < 125) lv_label_set_text(s_next, TXT_ALARM_NO_CLOCK);
    else if (wait < 0) lv_label_set_text(s_next, "");
    else lv_label_set_text_fmt(s_next, TXT_ALARM_IN, wait / 1440, wait / 60 % 24, wait % 60);
}

static void changed(void)
{
    keep();
    s_rang = -1;
    s_again = 0;
    refresh();
}

static void move_time(lv_event_t *event)
{
    const int minutes = (intptr_t)lv_event_get_user_data(event);
    const int total = (s_alarm.hour * 60 + s_alarm.minute + minutes + 1440) % 1440;
    s_alarm.hour = total / 60;
    s_alarm.minute = total % 60;
    s_alarm.on = true;
    changed();
}

static void toggle_day(lv_event_t *event)
{
    s_alarm.days ^= 1u << (intptr_t)lv_event_get_user_data(event);
    changed();
}

static void toggle_on(lv_event_t *event)
{
    s_alarm.on = !s_alarm.on;
    changed();
}

static void try_now(lv_event_t *event) { ring(); }

static void set_volume(int percent, bool kept)
{
    s_alarm.volume = percent;
    if (kept) keep();
}

static lv_obj_t *add_row(lv_obj_t *parent, int height)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), height);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row, eos_ui_px(6), 0);
    lv_obj_set_scrollable(row, false);
    return row;
}

static lv_obj_t *add_button(lv_obj_t *row, const char *text, int width, lv_event_cb_t clicked, intptr_t data)
{
    lv_obj_t *button = lv_button_create(row);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, width, eos_ui_px(40));
    lv_obj_set_style_radius(button, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_outline_width(button, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(button, EOS_COLOR_TEXT, LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, (void *)data);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

/* ---- What it plays ---- */

static void chosen_source(lv_event_t *event)
{
    snprintf(s_alarm.source, sizeof(s_alarm.source), "%s", (const char *)lv_event_get_user_data(event));
    changed();
    show();
}

static void forget_source(lv_event_t *event) { free(lv_event_get_user_data(event)); }

static void add_source(lv_obj_t *list, const char *icon, const char *name, const char *source)
{
    char *kept = strdup(source);
    if (!kept) return;
    lv_obj_t *button = eos_ui_button(list, icon, name, NULL, chosen_source, kept);
    lv_obj_add_event_cb(button, forget_source, LV_EVENT_DELETE, kept);
}

static void add_track(const char *path, void *list)
{
    const char *slash = strrchr(path, '/');
    add_source(list, LV_SYMBOL_AUDIO, slash ? slash + 1 : path, path);
}

static void build_sources(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    add_source(list, LV_SYMBOL_BELL, TXT_ALARM_BEEPS, "");
    const char *name, *url;
    for (int i = 0; eos_ui_radio_station(i, &name, &url); i++) add_source(list, LV_SYMBOL_WIFI, name, url);
    eos_ui_music_each(add_track, list);
}

static const eos_screen_t s_sources = { .title = TXT_ALARM_SOUND, .build = build_sources, .back = show };

static void choose_source(lv_event_t *event) { eos_ui_show(&s_sources); }

static const char *source_name(void)
{
    if (!s_alarm.source[0]) return TXT_ALARM_BEEPS;
    const char *name, *url;
    for (int i = 0; eos_ui_radio_station(i, &name, &url); i++) {
        if (!strcmp(url, s_alarm.source)) return name;
    }
    const char *slash = strrchr(s_alarm.source, '/');
    return slash ? slash + 1 : s_alarm.source;
}

static void build(lv_obj_t *content)
{
    const int width = eos_ui_width(), gap = eos_ui_px(6);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(content, gap, 0);
    lv_obj_set_style_pad_hor(content, 2 * gap, 0);

    lv_obj_t *top = add_row(content, lv_font_get_line_height(eos_ui_layout()->clock));
    add_button(top, "- 1 h", width / 9, move_time, -60);
    add_button(top, "- 5", width / 12, move_time, -5);
    add_button(top, "- 1", width / 12, move_time, -1);
    s_time = lv_label_create(top);
    lv_obj_set_style_text_font(s_time, eos_ui_layout()->clock, 0);
    add_button(top, "+ 1", width / 12, move_time, 1);
    add_button(top, "+ 5", width / 12, move_time, 5);
    add_button(top, "+ 1 h", width / 9, move_time, 60);

    lv_obj_t *days = add_row(content, eos_ui_px(40));
    static const char *const names[] = TXT_ALARM_DAYS;
    for (int i = 0; i < 7; i++) s_days[i] = add_button(days, names[i], width / 9, toggle_day, i);

    lv_obj_t *middle = add_row(content, eos_ui_px(40));
    lv_obj_t *on = add_button(middle, "", width / 3, toggle_on, 0);
    s_on_label = lv_obj_get_child(on, 0);
    char text[96];
    snprintf(text, sizeof(text), LV_SYMBOL_AUDIO "  %.80s", source_name());
    lv_obj_t *source = add_button(middle, text, width * 2 / 5, choose_source, 0);
    lv_label_set_long_mode(lv_obj_get_child(source, 0), LV_LABEL_LONG_DOT);
    lv_obj_set_width(lv_obj_get_child(source, 0), width * 2 / 5 - 4 * gap);
    lv_obj_set_style_text_align(lv_obj_get_child(source, 0), LV_TEXT_ALIGN_CENTER, 0);
    add_button(middle, TXT_ALARM_TRY, width / 6, try_now, 0);

    lv_obj_t *volume = eos_ui_slider(content, LV_SYMBOL_VOLUME_MAX, 0, s_alarm.volume, set_volume);
    lv_obj_set_width(volume, lv_pct(100));
    s_next = lv_label_create(content);
    lv_obj_set_width(s_next, lv_pct(100));
    lv_obj_set_style_text_align(s_next, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_next, EOS_COLOR_MUTED, 0);
    refresh();
}

static void leave(void) { s_time = s_next = s_on_label = NULL; }

static void show(void)
{
    static const eos_screen_t screen = { .title = TXT_ALARM, .build = build, .refresh = refresh, .back = eos_ui_home, .leave = leave };
    eos_ui_show(&screen);
}

void eos_ui_alarm(void) { show(); }

/* alarm [HH:MM [volume] | on | off | stop] */
static int cmd_alarm(int argc, char **argv)
{
    int hour, minute;
    eos_display_lock();
    if (argc > 1 && sscanf(argv[1], "%d:%d", &hour, &minute) == 2 && hour >= 0 && hour < 24 && minute >= 0 && minute < 60) {
        s_alarm.hour = hour;
        s_alarm.minute = minute;
        s_alarm.on = true;
        if (argc > 2) s_alarm.volume = LV_CLAMP(0, atoi(argv[2]), 100);
        changed();
    } else if (argc > 1 && !strcmp(argv[1], "on")) {
        s_alarm.on = true;
        changed();
    } else if (argc > 1 && !strcmp(argv[1], "off")) {
        s_alarm.on = false;
        changed();
    } else if (argc > 1 && !strcmp(argv[1], "stop") && s_ringing) {
        quiet();
    }
    printf("alarm %s, %02d:%02d, days %s%s%s%s%s%s%s, volume %d%%, %s%s\n", s_alarm.on ? "on" : "off", s_alarm.hour, s_alarm.minute,
           s_alarm.days & 1 ? "M" : "-", s_alarm.days & 2 ? "T" : "-", s_alarm.days & 4 ? "W" : "-", s_alarm.days & 8 ? "T" : "-",
           s_alarm.days & 16 ? "F" : "-", s_alarm.days & 32 ? "S" : "-", s_alarm.days & 64 ? "S" : "-", s_alarm.volume,
           s_alarm.source[0] ? s_alarm.source : "beeps", s_ringing ? ", ringing" : "");
    eos_display_unlock();
    return 0;
}

void eos_ui_alarm_start(void)
{
    if (!eos_audio_present()) return;
    load();
    lv_timer_create(watch, 1000, NULL);
    const esp_console_cmd_t command = { .command = "alarm", .help = "Show or set the alarm clock", .hint = "[HH:MM [volume]|on|off|stop]", .func = cmd_alarm };
    esp_console_cmd_register(&command);
}
