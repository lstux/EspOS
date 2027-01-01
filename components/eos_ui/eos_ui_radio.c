/*
 * Web radios, played by eos_player. The stations are those of radios.txt on the SD card, or else in /data, one
 * "name | address | picture" a line (the picture is optional); without such a file, a few public ones.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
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
static char s_name[EOS_STATION_NAME];   /* of the station started last */
static int s_playing;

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

/* For the alarm clock: @return false past the last one */
bool eos_ui_radio_station(int index, const char **name, const char **url)
{
    if (index == 0 || !s_count) read_list();
    if (index < 0 || index >= s_count) return false;
    *name = s_stations[index].name;
    *url = s_stations[index].url;
    return true;
}

static void play(int index);

static const char *title(void) { return s_name; }

static void step(int by)
{
    if (s_count) play((s_playing + by + s_count) % s_count);
}

static const eos_media_source_t s_source = { .title = title, .step = step, .live = true };

static void play(int index)
{
    if (index < 0 || index >= s_count) return;
    s_playing = index;
    strlcpy(s_name, s_stations[index].name, sizeof(s_name));
    eos_player_play(s_stations[index].url);
    eos_ui_media_playing(&s_source, s_stations[index].url);
}

static void chosen(lv_event_t *event) { play((intptr_t)lv_event_get_user_data(event)); }

static void build(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_media_page(content, EOS_MEDIA_RADIO);
    for (int i = 0; i < s_count; i++) {
        lv_obj_t *button = eos_ui_button(list, LV_SYMBOL_AUDIO, s_stations[i].name, NULL, chosen, (void *)(intptr_t)i);
        const char *image = s_stations[i].image;
        if (image[0]) eos_ui_art_button(button, image, image);
    }
}

void eos_ui_radio(void)
{
    static const eos_screen_t screen = { .build = build, .back = eos_ui_home, .leave = eos_ui_media_leave };
    read_list();
    eos_ui_show(&screen);
}
