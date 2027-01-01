/* The colours of the interface: all of them come from one accent colour, on a dark or a light background. */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_display.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_console.h"

/* The names that the theme command takes, then the colours, in the order of TXT_COLOUR_NAMES */
static const struct { const char *name; uint32_t accent; } s_presets[] = {
    { "green", 0x2BB08A }, { "blue", 0x4C8DF5 }, { "purple", 0x9A72E8 }, { "pink", 0xE0609E },
    { "red", 0xE35D4F }, { "orange", 0xE8893A }, { "yellow", 0xD9B32E }, { "grey", 0x9AA7A4 },
};
static const char *const s_labels[] = TXT_COLOUR_NAMES;
#define PRESET_COUNT (sizeof(s_presets) / sizeof(s_presets[0]))

static uint32_t s_accent = 0x2BB08A;
static bool s_light;
static eos_ui_colors_t s_colors;

const eos_ui_colors_t *eos_ui_colors(void) { return &s_colors; }

/* @param percent how much of the accent colour goes into @a base */
static lv_color_t tint(uint32_t base, int percent) { return lv_color_mix(lv_color_hex(s_accent), lv_color_hex(base), percent * 255 / 100); }

static void make_colors(void)
{
    const lv_color_t accent = lv_color_hex(s_accent);
    s_colors = (eos_ui_colors_t){
        .background = s_light ? tint(0xF8FAF9, 5) : tint(0x0F1212, 4),
        .wallpaper = s_light ? tint(0xFFFFFF, 45) : tint(0x101514, 45),
        .surface = s_light ? tint(0xE6EAE9, 14) : tint(0x1F2626, 9),
        .icon = s_light ? tint(0x3C4644, 35) : tint(0x343D3C, 12),
        .text = lv_color_hex(s_light ? 0x17201E : 0xE6ECEA),
        .muted = lv_color_hex(s_light ? 0x56625F : 0x93A19D),
        .accent = accent,
        .on_accent = lv_color_luminance(accent) > 110 ? lv_color_black() : lv_color_white(),
    };
}

static void apply(void)
{
    make_colors();
    eos_ui_wallpaper_make();
    lv_display_t *display = lv_display_get_default();
    lv_display_set_theme(display, lv_theme_default_init(display, s_colors.accent, s_colors.accent, !s_light, eos_ui_layout()->text));
}

/* "dark" or "light", a colour's name or #RRGGBB. @return false when it is none of these */
static bool parse(const char *word)
{
    if (strcmp(word, "dark") == 0 || strcmp(word, "light") == 0) {
        s_light = word[0] == 'l';
        return true;
    }
    for (size_t i = 0; i < PRESET_COUNT; i++) {
        if (strcmp(word, s_presets[i].name) != 0) continue;
        s_accent = s_presets[i].accent;
        return true;
    }
    if (word[0] != '#' || strlen(word) != 7 || strspn(word + 1, "0123456789abcdefABCDEF") != 6) return false;
    s_accent = strtoul(word + 1, NULL, 16);
    return true;
}

static void describe(char *out, size_t size) { snprintf(out, size, "%s #%06X", s_light ? "light" : "dark", (unsigned)s_accent); }

static void change(void)
{
    char text[24];
    describe(text, sizeof(text));
    eos_config_set("theme", text);
    apply();
    eos_ui_color_frame();
    eos_ui_show(eos_ui_current());
}

/* ---- Command ---- */

static int cmd_theme(int argc, char **argv)
{
    eos_display_lock();
    const uint32_t accent = s_accent;
    const bool light = s_light;
    bool ok = true;
    for (int i = 1; i < argc && ok; i++) ok = parse(argv[i]);
    if (!ok) {
        s_accent = accent;
        s_light = light;
    } else if (argc > 1) {
        change();
    }
    char text[24];
    describe(text, sizeof(text));
    eos_display_unlock();
    if (ok) {
        printf("%s\n", text);
        return 0;
    }
    printf("usage: theme [dark|light] [#RRGGBB");
    for (size_t i = 0; i < PRESET_COUNT; i++) printf("|%s", s_presets[i].name);
    printf("]\n");
    return 2;
}

void eos_ui_theme_start(void)
{
    char text[24];
    if (eos_config_get("theme", text, sizeof(text)) == ESP_OK) {
        char *rest = NULL;
        for (char *word = strtok_r(text, " ", &rest); word; word = strtok_r(NULL, " ", &rest)) parse(word);
    }
    apply();
    const esp_console_cmd_t command = { .command = "theme", .help = "Show or set the colours of the interface",
                                        .hint = "[dark|light] [colour]", .func = cmd_theme };
    esp_console_cmd_register(&command);
}

/* ---- Screen ---- */

static bool s_focus_mode;       /* the button for dark or light was the last one used */

static void choose_color(lv_event_t *event)
{
    s_accent = s_presets[(intptr_t)lv_event_get_user_data(event)].accent;
    s_focus_mode = false;
    change();
}

static void switch_mode(lv_event_t *event)
{
    s_light = !s_light;
    s_focus_mode = true;
    change();
}

static void build_theme(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    lv_obj_t *grid = eos_ui_icon_grid(list, eos_ui_content_width());
    lv_obj_set_width(grid, lv_pct(100));
    lv_obj_set_style_pad_hor(grid, 0, 0);
    lv_obj_t *selected = NULL;
    for (size_t i = 0; i < PRESET_COUNT; i++) {
        const bool current = s_presets[i].accent == s_accent;
        lv_obj_t *icon = eos_ui_icon(grid, current ? LV_SYMBOL_OK : "", eos_ui_layout()->text, lv_color_hex(s_presets[i].accent), NULL,
                                     s_labels[i], choose_color, (void *)(intptr_t)i);
        if (current) selected = icon;
    }
    lv_obj_t *mode = eos_ui_button(list, LV_SYMBOL_TINT, s_light ? TXT_LIGHT_BACKGROUND : TXT_DARK_BACKGROUND, NULL, switch_mode, NULL);
    if (s_focus_mode) selected = mode;
    if (selected) lv_group_focus_obj(selected);
}

void eos_ui_theme(void)
{
    static const eos_screen_t screen = { .title = TXT_COLOURS, .pane = EOS_PANE_COLOURS, .build = build_theme, .back = eos_ui_leave_settings };
    s_focus_mode = false;
    eos_ui_show(&screen);
}

void eos_ui_theme_summary(char *out, size_t size)
{
    char color[8];
    snprintf(color, sizeof(color), "#%06X", (unsigned)s_accent);
    const char *label = color;
    for (size_t i = 0; i < PRESET_COUNT; i++) {
        if (s_presets[i].accent == s_accent) label = s_labels[i];
    }
    snprintf(out, size, s_light ? TXT_COLOUR_SUMMARY_LIGHT : TXT_COLOUR_SUMMARY_DARK, label);
}
