/*
 * The audio app: three tabs (the files of the card, the web radios, the podcasts) over one bar that shows what plays
 * and drives it. Each tab has its list (eos_ui_music.c, eos_ui_radio.c, eos_ui_podcasts.c); the bar asks the one that
 * started what plays, whatever the tab shown. It goes on when the app is left.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_audio.h"
#include "eos_player.h"

#include <string.h>

static const eos_media_source_t *s_source;     /* of what was started last, NULL at first */
static char s_started[512];                     /* its file or address */
static lv_timer_t *s_watch;

static lv_obj_t *s_title, *s_state, *s_filled, *s_play_label;      /* only while a tab is shown */
static lv_obj_t *s_strip, *s_large;
static int s_style;

static const char *name_of(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

static void refresh(void)
{
    if (!s_title) return;
    static eos_player_status_t status;      /* large: not on the stack */
    eos_player_status(&status);
    const bool ours = s_source && status.path[0] && strcmp(status.path, s_started) == 0;
    lv_label_set_text(s_title, ours ? s_source->title() : status.path[0] ? name_of(status.path) : TXT_MEDIA_NOTHING);
    char text[64] = "";
    if (!status.playing) {
        if (status.error != ESP_OK && status.path[0]) {
            lv_snprintf(text, sizeof(text), "%s", status.error == ESP_ERR_NOT_SUPPORTED ? TXT_RADIO_FORMAT : status.path[0] == '/' ? TXT_MUSIC_CANNOT : TXT_RADIO_LOST);
        }
    } else if (status.buffering || !status.rate) {
        lv_snprintf(text, sizeof(text), "%s", TXT_RADIO_CONNECTING);
    } else if (status.duration) {
        lv_snprintf(text, sizeof(text), "%d:%02d / %d:%02d", status.seconds / 60, status.seconds % 60, status.duration / 60, status.duration % 60);
    } else if (status.path[0] != '/' && ours && s_source->live) {
        lv_snprintf(text, sizeof(text), "%s", TXT_RADIO_LIVE);
    } else {
        lv_snprintf(text, sizeof(text), "%d:%02d", status.seconds / 60, status.seconds % 60);
    }
    lv_label_set_text(s_state, text);
    const int percent = status.playing && status.duration > 0 ? LV_MIN(100 * status.seconds / status.duration, 100) : 0;
    lv_obj_set_width(s_filled, lv_pct(percent));
    lv_label_set_text(s_play_label, status.playing && !status.paused ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

/* Runs whatever the screen: a source may have to follow with the next one, or to keep where it is */
static void watch(lv_timer_t *timer)
{
    static eos_player_status_t status;
    eos_player_status(&status);
    if (s_source && s_source->tick && strcmp(status.path, s_started) == 0) s_source->tick();
    refresh();
}

void eos_ui_media_playing(const eos_media_source_t *source, const char *path)
{
    s_source = source;
    strlcpy(s_started, path, sizeof(s_started));
    refresh();
}

/* ---- Buttons ---- */

static void previous(lv_event_t *event)
{
    if (s_source) s_source->step(-1);
    refresh();
}

static void next(lv_event_t *event)
{
    if (s_source) s_source->step(1);
    refresh();
}

static void play_pause(lv_event_t *event)
{
    static eos_player_status_t status;
    eos_player_status(&status);
    if (status.playing) {
        eos_player_pause(!status.paused);
        if (s_source && s_source->stopping) s_source->stopping();
    } else if (s_source) {
        s_source->step(0);          /* the same again */
    }
    refresh();
}

static void stop(lv_event_t *event)
{
    if (s_source && s_source->stopping) s_source->stopping();
    eos_player_stop();
    refresh();
}

static void set_volume(int percent, bool keep)
{
    if (keep) eos_audio_set_volume(percent);
    else eos_audio_preview_volume(percent);
}

static void tab_chosen(lv_event_t *event)
{
    const eos_media_t tab = (intptr_t)lv_event_get_user_data(event);
    if (tab == EOS_MEDIA_MUSIC) eos_ui_music();
    else if (tab == EOS_MEDIA_RADIO) eos_ui_radio();
    else eos_ui_podcasts();
}

/* ---- The moving picture: a strip above the bar, and large over the list, where a touch changes it ---- */

static void large_touched(lv_event_t *event)
{
    if (++s_style < EOS_VISUAL_STYLES) {
        eos_ui_visual_style(s_large, s_style);
        return;
    }
    s_style = 0;                /* after the last one, back to the list */
    lv_obj_delete_async(s_large);
    s_large = NULL;
    lv_obj_set_hidden(s_strip, false);
}

static void strip_touched(lv_event_t *event)
{
    lv_obj_t *content = lv_event_get_user_data(event);
    if (s_large) return;
    const int height = lv_obj_get_style_height(content, 0) - lv_obj_get_height(lv_obj_get_parent(s_strip));
    s_large = eos_ui_visual(content, eos_ui_width(), height, s_style);
    lv_obj_set_pos(s_large, 0, 0);
    lv_obj_set_style_bg_color(s_large, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_bg_opa(s_large, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(s_large, large_touched, LV_EVENT_CLICKED, NULL);
    lv_obj_set_hidden(s_strip, true);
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

static lv_obj_t *add_button(lv_obj_t *bar, const char *text, int width, lv_event_cb_t clicked, intptr_t data, bool chosen)
{
    lv_obj_t *button = lv_button_create(bar);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, width, lv_pct(100));
    lv_obj_set_style_radius(button, eos_ui_px(12), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, chosen ? EOS_COLOR_ACCENT : EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_text_color(button, chosen ? EOS_COLOR_ON_ACCENT : EOS_COLOR_TEXT, 0);
    lv_obj_set_style_outline_width(button, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(button, EOS_COLOR_TEXT, LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, (void *)data);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

static lv_obj_t *add_row(lv_obj_t *parent, int width, int height, int gap)
{
    lv_obj_t *row = add_box(parent, width, height);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, gap, 0);
    return row;
}

lv_obj_t *eos_ui_media_page(lv_obj_t *content, eos_media_t tab)
{
    const int width = eos_ui_width(), total = lv_obj_get_style_height(content, 0), gap = eos_ui_px(6);
    const int line = lv_font_get_line_height(eos_ui_layout()->text), button = eos_ui_px(40);
    const int strip = eos_ui_px(44);
    const int top_height = button + 2 * gap, bar_height = strip + 2 * line + button + 6 * gap;
    lv_obj_set_scrollable(content, false);

    lv_obj_t *tabs = add_row(content, width - 2 * gap, button, gap);
    lv_obj_set_pos(tabs, gap, gap);
    static const char *const names[] = { TXT_MUSIC, TXT_RADIO, TXT_PODCASTS };
    for (int i = 0; i < 3; i++) lv_obj_set_flex_grow(add_button(tabs, names[i], 0, tab_chosen, i, i == (int)tab), 1);

    lv_obj_t *middle = add_box(content, width, total - top_height - bar_height);
    lv_obj_set_pos(middle, 0, top_height);

    lv_obj_t *bar = add_box(content, width, bar_height);
    lv_obj_set_pos(bar, 0, total - bar_height);
    s_large = NULL;
    s_strip = eos_ui_visual(bar, width - 2 * gap, strip, 0);
    lv_obj_set_pos(s_strip, gap, 0);
    lv_obj_add_event_cb(s_strip, strip_touched, LV_EVENT_CLICKED, content);
    s_title = lv_label_create(bar);
    lv_obj_set_width(s_title, width - 4 * gap);
    lv_obj_set_height(s_title, line);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, strip + gap);
    s_state = lv_label_create(bar);
    lv_obj_set_style_text_color(s_state, EOS_COLOR_MUTED, 0);
    lv_obj_align(s_state, LV_ALIGN_TOP_MID, 0, strip + gap + line);
    lv_obj_t *track = add_box(bar, width - 8 * gap, LV_MAX(gap / 2, 3));
    lv_obj_align(track, LV_ALIGN_TOP_MID, 0, strip + 2 * gap + 2 * line);
    lv_obj_set_style_bg_color(track, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    s_filled = add_box(track, 0, lv_pct(100));
    lv_obj_set_style_bg_color(s_filled, EOS_COLOR_ACCENT, 0);
    lv_obj_set_style_bg_opa(s_filled, LV_OPA_COVER, 0);

    lv_obj_t *controls = add_row(bar, width - 2 * gap, button, gap);
    lv_obj_align(controls, LV_ALIGN_BOTTOM_MID, 0, -gap);
    static const char *const symbols[] = { LV_SYMBOL_PREV, LV_SYMBOL_PLAY, LV_SYMBOL_STOP, LV_SYMBOL_NEXT };
    static const lv_event_cb_t actions[] = { previous, play_pause, stop, next };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = add_button(controls, symbols[i], eos_ui_px(52), actions[i], 0, false);
        lv_group_remove_obj(b);
        if (i == 1) s_play_label = lv_obj_get_child(b, 0);
    }
    lv_obj_t *slider = eos_ui_slider(controls, LV_SYMBOL_VOLUME_MAX, 0, eos_audio_volume(), set_volume);
    lv_obj_set_width(slider, 0);
    lv_obj_set_flex_grow(slider, 1);

    if (!s_watch) s_watch = lv_timer_create(watch, 500, NULL);
    refresh();
    return eos_ui_list(middle);
}

void eos_ui_media_leave(void) { s_title = s_state = s_filled = s_play_label = s_strip = s_large = NULL; }
