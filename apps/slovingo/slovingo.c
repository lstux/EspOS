/*
 * A trial for Slovingo as an app of the SD card: a screen made with LVGL (eos_lv.h), and fonts of its own for the
 * Slovak letters. A few words, four answers to choose from. "Quitter", Esc or B to leave.
 */
#include <stdio.h>
#include <string.h>
#include "eos_app.h"
#include "eos_input.h"
#include "eos_lv.h"
#include "esp_random.h"

LV_FONT_DECLARE(slovingo_text)
LV_FONT_DECLARE(slovingo_big)

#define GREEN lv_color_hex(0x2bb08a)
#define RED lv_color_hex(0xd8584a)
#define PAPER lv_color_hex(0x17211f)
#define CARD lv_color_hex(0x25332f)

static const char *const s_words[][2] = {
    { "Ahoj", "Salut" }, { "Dobrý deň", "Bonjour" }, { "Dovidenia", "Au revoir" }, { "Ďakujem", "Merci" },
    { "Prosím", "S'il te plaît" }, { "Prepáčte", "Excusez-moi" }, { "Áno", "Oui" }, { "Nie", "Non" },
    { "Dobrú noc", "Bonne nuit" }, { "Koľko?", "Combien ?" },
};
#define WORDS (int)(sizeof(s_words) / sizeof(s_words[0]))

static lv_obj_t *s_word, *s_score, *s_bar, *s_answers[4];
static int s_asked, s_right, s_number;
static lv_timer_t *s_next;
static volatile bool s_quit;

static void label_of(lv_obj_t *button, const char *text) { lv_label_set_text(lv_obj_get_child(button, 0), text); }

static void ask(void)
{
    s_asked = (s_asked + 1 + esp_random() % (WORDS - 1)) % WORDS;      /* never the same twice */
    lv_label_set_text(s_word, s_words[s_asked][0]);
    int choices[4], count = 1;
    choices[0] = s_asked;
    while (count < 4) {
        const int pick = esp_random() % WORDS;
        int i = 0;
        while (i < count && choices[i] != pick) i++;
        if (i == count) choices[count++] = pick;
    }
    const int turn = esp_random() % 4;
    for (int i = 0; i < 4; i++) {
        const int word = choices[(i + turn) % 4];
        label_of(s_answers[i], s_words[word][1]);
        lv_obj_set_style_bg_color(s_answers[i], CARD, 0);
        lv_obj_remove_state(s_answers[i], LV_STATE_DISABLED);
    }
}

static void next(lv_timer_t *timer)
{
    lv_timer_delete(s_next);
    s_next = NULL;
    ask();
}

static void answered(lv_event_t *event)
{
    if (s_next) return;
    lv_obj_t *button = lv_event_get_target_obj(event);
    bool right = false;
    for (int i = 0; i < 4; i++) {
        lv_obj_t *label = lv_obj_get_child(s_answers[i], 0);
        const bool good = strcmp(lv_label_get_text(label), s_words[s_asked][1]) == 0;
        if (good) {
            lv_obj_set_style_bg_color(s_answers[i], GREEN, 0);
            right = s_answers[i] == button;
        }
    }
    if (!right) lv_obj_set_style_bg_color(button, RED, 0);
    s_number++;
    s_right += right;
    lv_label_set_text_fmt(s_score, "%d / %d", s_right, s_number);
    lv_bar_set_value(s_bar, s_number % 11, LV_ANIM_OFF);
    s_next = lv_timer_create(next, right ? 700 : 1800, NULL);
}

static void quit(lv_event_t *event) { s_quit = true; }

static lv_obj_t *button(lv_obj_t *parent, int width, int height, lv_event_cb_t clicked)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, width, height);
    lv_obj_set_style_radius(b, 16, 0);
    lv_obj_set_style_bg_color(b, CARD, 0);
    lv_obj_add_event_cb(b, clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(b);
    lv_obj_center(label);
    return b;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_align_t align, int x, int y)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_align(label, align, x, y);
    return label;
}

static void build(lv_obj_t *screen)
{
    const int width = lv_obj_get_width(screen), height = lv_obj_get_height(screen), gap = 16;
    const int w = (width - 3 * gap) / 2, h = height / 6;
    lv_obj_set_style_bg_color(screen, PAPER, 0);
    lv_obj_set_style_text_font(screen, &slovingo_text, 0);
    lv_obj_set_scrollable(screen, false);

    lv_label_set_text(text(screen, &slovingo_text, LV_ALIGN_TOP_LEFT, gap, gap + 40), "Slovingo");
    s_score = text(screen, &slovingo_text, LV_ALIGN_TOP_MID, 0, gap + 40);
    lv_label_set_text(s_score, "0 / 0");
    lv_obj_t *leave = button(screen, 150, 56, quit);
    lv_obj_align(leave, LV_ALIGN_TOP_RIGHT, -gap, gap + 28);
    label_of(leave, "Quitter");

    s_bar = lv_bar_create(screen);
    lv_obj_set_size(s_bar, width - 2 * gap, 10);
    lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, gap + 100);
    lv_bar_set_range(s_bar, 0, 10);
    lv_obj_set_style_bg_color(s_bar, GREEN, LV_PART_INDICATOR);

    s_word = text(screen, &slovingo_big, LV_ALIGN_TOP_MID, 0, gap + 140);
    for (int i = 0; i < 4; i++) {
        s_answers[i] = button(screen, w, h, answered);
        lv_obj_align(s_answers[i], LV_ALIGN_BOTTOM_LEFT, gap + (i % 2) * (w + gap), -gap - (1 - i / 2) * (h + gap));
    }
    ask();
}

static int slovingo_main(int argc, char **argv)
{
    s_quit = false;
    s_next = NULL;
    s_number = s_right = 0;
    lv_obj_t *screen = eos_lv_begin();
    if (!screen) {
        printf("slovingo: this board cannot lend LVGL to apps\n");
        return 1;
    }
    eos_display_lock();
    lv_obj_update_layout(screen);
    build(screen);
    eos_display_unlock();
    while (!s_quit) {
        eos_key_t key;
        if (eos_key_read(&key, 100) && key == EOS_KEY_BACK) break;
    }
    eos_display_lock();
    if (s_next) lv_timer_delete(s_next);        /* it would call a function that is gone */
    eos_display_unlock();
    eos_lv_end();
    return 0;
}

EOS_APP(slovingo_main)
