/*
 * Web radios, played by eos_player. The stations are those of radios.txt on the SD card, or else in /data, one
 * "name | address | picture" a line (the picture is optional); without such a file, a few public ones.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_audio.h"
#include "eos_player.h"
#include "eos_stations.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOST_STATIONS 100

static const char *const s_built_in[] = {
    "France Inter | http://icecast.radiofrance.fr/franceinter-midfi.mp3 | https://www.radiofrance.fr/external/favicons/franceinter/favicon.png",
    "franceinfo | http://icecast.radiofrance.fr/franceinfo-midfi.mp3 | https://www.radiofrance.fr/external/favicons/franceinfo/favicon.png",
    "France Culture | http://icecast.radiofrance.fr/franceculture-midfi.mp3 | https://www.radiofrance.fr/external/favicons/franceculture/favicon.png",
    "France Musique | http://icecast.radiofrance.fr/francemusique-midfi.mp3 | https://www.radiofrance.fr/external/favicons/francemusique/favicon.png",
    "FIP | http://icecast.radiofrance.fr/fip-midfi.mp3 | https://www.radiofrance.fr/external/favicons/fip/favicon.png",
    "Mouv' | http://icecast.radiofrance.fr/mouv-midfi.mp3 | https://www.radiofrance.fr/external/favicons/mouv/favicon.png",
    "Rádio Slovensko | https://icecast.stv.livebox.sk/slovensko_128.mp3 | https://www.stvr.sk/apple-touch-icon.png",
    "Rádio_FM | https://icecast.stv.livebox.sk/fm_128.mp3 | https://www.stvr.sk/apple-touch-icon.png",
    "Rádio Devín | https://icecast.stv.livebox.sk/devin_128.mp3 | https://www.stvr.sk/apple-touch-icon.png",
};

static eos_station_t *s_stations;
static int s_count;

static lv_obj_t *s_title, *s_state;     /* only while the screen is shown */

static void add(const char *line)
{
    if (s_count < MOST_STATIONS && eos_station_parse(line, &s_stations[s_count])) s_count++;
}

static void read_list(void)
{
    free(s_stations);
    s_count = 0;
    s_stations = malloc(MOST_STATIONS * sizeof(*s_stations));
    if (!s_stations) return;
    FILE *file = fopen("/sd/radios.txt", "r");
    if (!file) file = fopen("/data/radios.txt", "r");
    if (file) {
        char line[600];
        while (fgets(line, sizeof(line), file)) add(line);
        fclose(file);
    }
    if (!s_count) {
        for (size_t i = 0; i < sizeof(s_built_in) / sizeof(s_built_in[0]); i++) add(s_built_in[i]);
    }
}

static void refresh(void)
{
    if (!s_title) return;
    eos_player_status_t status;
    eos_player_status(&status);
    const char *name = NULL;
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_stations[i].url, status.path) == 0) name = s_stations[i].name;
    }
    lv_label_set_text(s_title, name ? name : TXT_RADIO_CHOOSE);
    const char *state = "";
    if (name && status.playing) state = status.buffering || !status.rate ? TXT_RADIO_CONNECTING : TXT_RADIO_LIVE;
    else if (name && status.error != ESP_OK) state = status.error == ESP_ERR_NOT_SUPPORTED ? TXT_RADIO_FORMAT : TXT_RADIO_LOST;
    lv_label_set_text(s_state, state);
}

static void chosen(lv_event_t *event)
{
    eos_player_play(s_stations[(intptr_t)lv_event_get_user_data(event)].url);
    refresh();
}

static void stop(lv_event_t *event)
{
    eos_player_stop();
    refresh();
}

static void set_volume(int percent, bool keep)
{
    if (keep) eos_audio_set_volume(percent);
    else eos_audio_preview_volume(percent);
}

static void build(lv_obj_t *content)
{
    const int width = eos_ui_width(), total = lv_obj_get_style_height(content, 0), gap = eos_ui_px(6);
    const int line = lv_font_get_line_height(eos_ui_layout()->text);
    const int bar_height = 2 * line + eos_ui_px(44) + 4 * gap;
    lv_obj_set_scrollable(content, false);

    lv_obj_t *top = lv_obj_create(content);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, width, total - bar_height);
    lv_obj_t *list = eos_ui_list(top);
    for (int i = 0; i < s_count; i++) {
        lv_obj_t *button = eos_ui_button(list, LV_SYMBOL_AUDIO, s_stations[i].name, NULL, chosen, (void *)(intptr_t)i);
        const char *image = s_stations[i].image;
        if (image[0]) eos_ui_art_button(button, image, image);
    }

    lv_obj_t *bar = lv_obj_create(content);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, width, bar_height);
    lv_obj_set_pos(bar, 0, total - bar_height);
    lv_obj_set_scrollable(bar, false);
    s_title = lv_label_create(bar);
    lv_obj_align(s_title, LV_ALIGN_TOP_MID, 0, gap);
    s_state = lv_label_create(bar);
    lv_obj_set_style_text_color(s_state, EOS_COLOR_MUTED, 0);
    lv_obj_align(s_state, LV_ALIGN_TOP_MID, 0, gap + line);

    lv_obj_t *controls = lv_obj_create(bar);
    lv_obj_remove_style_all(controls);
    lv_obj_set_size(controls, width - 2 * gap, eos_ui_px(44));
    lv_obj_align(controls, LV_ALIGN_BOTTOM_MID, 0, -gap);
    lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(controls, gap, 0);
    lv_obj_set_scrollable(controls, false);
    lv_obj_t *button = lv_button_create(controls);
    lv_group_remove_obj(button);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, eos_ui_px(70), lv_pct(100));
    lv_obj_set_style_radius(button, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(button, stop, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, LV_SYMBOL_STOP);
    lv_obj_center(label);
    lv_obj_t *slider = eos_ui_slider(controls, LV_SYMBOL_VOLUME_MAX, 0, eos_audio_volume(), set_volume);
    lv_obj_set_width(slider, 0);
    lv_obj_set_flex_grow(slider, 1);
    refresh();
}

static void leave(void) { s_title = s_state = NULL; }

void eos_ui_radio(void)
{
    static const eos_screen_t screen = { .build = build, .refresh = refresh, .back = eos_ui_home, .leave = leave };
    read_list();
    eos_ui_show(&screen);
}
