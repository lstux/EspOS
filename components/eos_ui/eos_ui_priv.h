#pragma once
#include "eos_input.h"
#include "eos_fonts.h"
#include "lvgl.h"

/** Set by the theme that was chosen in the settings */
typedef struct {
    lv_color_t background, wallpaper, surface;
    lv_color_t icon;            /* behind the system's icons */
    lv_color_t text, muted;
    lv_color_t accent, on_accent;
} eos_ui_colors_t;

const eos_ui_colors_t *eos_ui_colors(void);

#define EOS_COLOR_BACKGROUND (eos_ui_colors()->background)
#define EOS_COLOR_WALLPAPER (eos_ui_colors()->wallpaper)
#define EOS_COLOR_SURFACE (eos_ui_colors()->surface)
#define EOS_COLOR_ICON (eos_ui_colors()->icon)
#define EOS_COLOR_TEXT (eos_ui_colors()->text)
#define EOS_COLOR_MUTED (eos_ui_colors()->muted)
#define EOS_COLOR_ACCENT (eos_ui_colors()->accent)
#define EOS_COLOR_ON_ACCENT (eos_ui_colors()->on_accent)

/*
 * The interface has four levels, by the size of the display. Small ones, around 160x160, show the essentials. Large
 * ones, from 480x320, get more on the home screen. Huge ones, from 800x480, get larger fonts and icons, a home screen
 * with pages, and the settings next to their list.
 */
typedef enum { EOS_UI_SMALL, EOS_UI_STANDARD, EOS_UI_LARGE, EOS_UI_HUGE } eos_ui_level_t;

typedef struct {
    eos_ui_level_t level;
    int status_height, title_height, navigation_height, keyboard_height;
    int icon_size;
    int cell_width;             /* the least, for an icon and its name */
    const lv_font_t *text, *title, *big, *clock, *mono, *icons;
} eos_ui_layout_t;

const eos_ui_layout_t *eos_ui_layout(void);
/** A length drawn for the usual displays, made larger on huge ones */
int eos_ui_px(int length);
int eos_ui_width(void);
int eos_ui_height(void);
/** The width of what is being built: less than the display's when the list of the settings is next to it */
int eos_ui_content_width(void);
/** True when the settings are shown next to their list */
bool eos_ui_two_panes(void);
bool eos_ui_touch(void);
/** True in a callback that comes from a finger */
bool eos_ui_touching(void);

/* In eos_font_icons */
#define EOS_ICON_TERMINAL "\xEF\x84\xA0"
#define EOS_ICON_APPS "\xEF\x80\x8A"
#define EOS_ICON_WIFI "\xEF\x87\xAB"
#define EOS_ICON_SETTINGS "\xEF\x80\x93"
#define EOS_ICON_BRIGHTNESS "\xEF\x86\x85"
#define EOS_ICON_FILES "\xEF\x81\xBC"
#define EOS_ICON_WEB "\xEF\x82\xAC"
#define EOS_ICON_CHIP "\xEF\x8B\x9B"
#define EOS_ICON_CALCULATOR "\xEF\x87\xAC"
#define EOS_ICON_MINES "\xEF\x87\xA2"
#define EOS_ICON_PAINT "\xEF\x87\xBC"
/* Only in the huge ones */
#define EOS_ICON_RADIO "\xEF\x94\x99"
#define EOS_ICON_PODCASTS "\xEF\x8B\x8E"
#define EOS_ICON_MUSIC "\xEF\x80\x81"
#define EOS_ICON_IMAGES "\xEF\x80\xBE"
#define EOS_ICON_ALARM "\xEF\x83\xB3"
#define EOS_ICON_WEATHER "\xEF\x9B\x84"
#define EOS_ICON_STORE "\xEF\x95\x8E"
#define EOS_ICON_BLUETOOTH "\xEF\x8A\x93"
#define EOS_ICON_COLOURS "\xEF\x94\xBF"

/* ---- The alarm clock (boards with sound) ---- */

void eos_ui_alarm(void);
/** Starts watching the time, and adds the "alarm" command. Call with the display locked. */
void eos_ui_alarm_start(void);
bool eos_ui_radio_station(int index, const char **name, const char **url);
void eos_ui_music_each(void (*visit)(const char *path, void *context), void *context);

/* The weather (huge displays) */
void eos_ui_weather(void);

/* ---- The places of the huge home screen's icons (eos_ui_places.c) ---- */

void eos_ui_places_start(void);
/** An icon to be placed: @a id is kept with its place; a removable one is the file of an app */
void eos_ui_places_add(const char *id, bool removable);
/**
 * Fills the pager with pages of icons, each at its place. @param make creates the icon of the index, in the order of
 * eos_ui_places_add() @param again rebuilds the screen after a change
 */
void eos_ui_places_build(lv_obj_t *content, lv_obj_t *pager, lv_obj_t *dock, int width, int height, lv_obj_t *(*make)(lv_obj_t *grid, int index), void (*again)(void));
bool eos_ui_places_editing(void);
void eos_ui_places_leave(void);

/* The store (huge displays), and running an app as the icons do */
void eos_ui_store(void);
void eos_ui_run_app(const char *path);

/* ---- Screens ---- */

/* The entries of the settings */
typedef enum {
    EOS_PANE_NONE, EOS_PANE_WIFI, EOS_PANE_BLUETOOTH, EOS_PANE_COLOURS, EOS_PANE_ORIENTATION, EOS_PANE_NAME, EOS_PANE_GPIO, EOS_PANE_ABOUT,
} eos_ui_pane_t;

typedef struct {
    /** NULL to leave its place to the content */
    const char *title;
    bool wallpaper;
    /** The entry of the settings that this screen belongs to */
    eos_ui_pane_t pane;
    void (*build)(lv_obj_t *content);
    /** Called every second while the screen is shown. Can be NULL. */
    void (*refresh)(void);
    /** Gets the keys instead of LVGL. @return false to leave the key to the interface. Can be NULL. */
    bool (*key)(eos_key_t key);
    void (*back)(void);
    /** Called before the content goes away, whatever comes next. Can be NULL. */
    void (*leave)(void);
} eos_screen_t;

/** Replaces the content of the display. LVGL callbacks can call it on their own screen. */
void eos_ui_show(const eos_screen_t *screen);
const eos_screen_t *eos_ui_current(void);

void eos_ui_home(void);
/** Quick settings and recent apps, over any screen */
void eos_ui_recents(void);
void eos_ui_terminal(void);
void eos_ui_wifi(void);
void eos_ui_bluetooth(void);
/** The list or, with two panes, its first entry */
void eos_ui_settings(void);
/** Leaves an entry of the settings: to their list or, when it is already there, to the home screen */
void eos_ui_leave_settings(void);
/** The list, for eos_ui_show(). @param current the entry to highlight */
void eos_ui_settings_list(lv_obj_t *parent, eos_ui_pane_t current);
/** Every second while the list is next to an entry */
void eos_ui_settings_list_refresh(void);
/** The free pins, then the one that was opened last */
void eos_ui_gpio(void);
void eos_ui_gpio_pin(void);
/** The files, in the folder that was shown last */
void eos_ui_files(void);
/** Makes eos_ui_files() show the folder of the file @a path */
void eos_ui_files_select(const char *path);
/** Opens a file in the text editor. It is created when it is first saved. */
void eos_ui_edit(const char *path);
/** The open file, when it has changes that are not saved, or NULL */
const char *eos_ui_edit_unsaved(void);
/** Registers the command */
void eos_ui_edit_start(void);
void eos_ui_calc(void);
void eos_ui_mines(void);
void eos_ui_paint(void);
/** False without a touch screen, or without the PSRAM for the picture: the app is then not listed */
bool eos_ui_paint_available(void);
/** Music, on the boards with sound */
/* The audio app (eos_ui_media.c): what its bar asks of the tab that started what plays */
typedef enum { EOS_MEDIA_MUSIC, EOS_MEDIA_RADIO, EOS_MEDIA_PODCASTS } eos_media_t;
typedef struct {
    const char *(*title)(void);
    void (*step)(int by);       /* -1, 1: the previous or next one; 0: the same again */
    void (*tick)(void);         /* twice a second, whatever the screen. Can be NULL */
    void (*stopping)(void);     /* the user is about to stop or pause. Can be NULL */
    bool live;                  /* without a duration, it is a live broadcast */
} eos_media_source_t;
/** The tabs and the bar of what plays. @return the list between them */
lv_obj_t *eos_ui_media_page(lv_obj_t *content, eos_media_t tab);
void eos_ui_media_leave(void);
/** A picture that moves with the sound (eos_ui_visual.c): 0 the spectrum, then the others */
lv_obj_t *eos_ui_visual(lv_obj_t *parent, int width, int height, int style);
void eos_ui_visual_style(lv_obj_t *visual, int style);
#define EOS_VISUAL_STYLES 4
/** Says what was just started */
void eos_ui_media_playing(const eos_media_source_t *source, const char *path);

void eos_ui_music(void);
/** Plays this file, and lists those of its folder */
void eos_ui_music_open(const char *path);
/** Web radios, on the boards with sound */
void eos_ui_radio(void);
/** Podcasts, on the boards with sound */
void eos_ui_podcasts(void);
/** Pictures, on huge displays with PSRAM */
void eos_ui_images(void);
/** Shows this picture, then the others of its folder. Back returns to the files. */
void eos_ui_images_open(const char *path);
bool eos_ui_images_available(void);
bool eos_ui_images_accepts(const char *path);
/** The choice of the colours */
void eos_ui_theme(void);

/**
 * Asks for a touch on each corner, to calibrate a resistive touch screen. Returns at once.
 * Does nothing on another touch screen.
 */
void eos_ui_calibrate(void);
/** Adds the "calibrate" command, and calibrates now if it was never done or the middle button is held down */
esp_err_t eos_ui_calibrate_start(void);

/** Gives the background of the home screen the colours of the theme. */
void eos_ui_wallpaper_make(void);
/** @return false when the display is not huge, or without the memory for it: a plain gradient takes its place */
bool eos_ui_wallpaper_apply(lv_obj_t *root, bool shown);

/** Loads the saved colours. Call before creating objects. */
void eos_ui_theme_start(void);
/** Gives the bars the colours of the theme */
void eos_ui_color_frame(void);

/**
 * True: the front buttons go back, home and to the recent apps when they are held down, and the navigation bar
 * says so. False: the left and right ones repeat.
 */
void eos_ui_navigation(bool shown);

/* ---- What several screens show ---- */

/** Local time, in strftime() format. @return false when the clock isn't set */
bool eos_ui_time(char *out, size_t size, const char *format);
/** "jeudi 24 décembre". @return false when the clock isn't set */
bool eos_ui_date(char *out, size_t size);
void eos_ui_wifi_summary(char *out, size_t size);
/** @return false when this firmware has no Bluetooth */
bool eos_ui_bluetooth_summary(char *out, size_t size);
/** "Bleu, fond sombre" */
void eos_ui_theme_summary(char *out, size_t size);
/** @return the new brightness */
int eos_ui_next_brightness(void);

/* ---- Widgets ---- */

/** A column that scrolls */
lv_obj_t *eos_ui_list(lv_obj_t *parent);
int eos_ui_list_width(const lv_obj_t *list);
/** A line of a list, with an icon of the text font. @param detail a second line, or NULL */
lv_obj_t *eos_ui_button(lv_obj_t *list, const char *icon, const char *text, const char *detail, lv_event_cb_t clicked, void *data);
void eos_ui_button_set_detail(lv_obj_t *button, const char *detail);
/* Pictures of stations and podcasts (eos_ui_art.c, boards with sound): key names the thumbnail kept, source is the
 * address or the file to make it from, which may be empty; instead is hidden once the picture shows, or NULL */
lv_obj_t *eos_ui_art(lv_obj_t *parent, const char *key, const char *source, int side, lv_obj_t *instead);
void eos_ui_art_fetch(const char *key, const char *source, int side);
void eos_ui_art_button(lv_obj_t *button, const char *key, const char *source);
int eos_ui_art_row_side(void);
lv_obj_t *eos_ui_text(lv_obj_t *list, const char *text);

/**
 * For touch screens: a line with an icon of the text font, a slider and its value.
 * @param set called with keep false while the finger moves, then true when it lets go
 */
lv_obj_t *eos_ui_slider(lv_obj_t *parent, const char *icon, int least, int value, void (*set)(int percent, bool keep));
/** Brightness, and volume on the boards with sound */
void eos_ui_sliders(lv_obj_t *parent);
/** Launcher icons, as many per line as fit in @a width pixels */
lv_obj_t *eos_ui_icon_grid(lv_obj_t *parent, int width);
int eos_ui_icon_columns(int width);
int eos_ui_icon_height(void);
/** @param font the font of @a icon. @param badge a small symbol in the corner, or NULL. @param name NULL for the icon alone */
lv_obj_t *eos_ui_icon(lv_obj_t *grid, const char *icon, const lv_font_t *font, lv_color_t color, const char *badge, const char *name,
                      lv_event_cb_t clicked, void *data);

/**
 * The on-screen keyboard, for @a field or, when it is NULL, to call @a type with each key. It is at the bottom of
 * @a parent, @a bottom pixels higher.
 */
lv_obj_t *eos_ui_keyboard(lv_obj_t *parent, int bottom, lv_obj_t *field, void (*type)(eos_key_t key));

/** A one-line text field. When it has the focus, OK or a touch opens the on-screen keyboard. */
lv_obj_t *eos_ui_text_field(lv_obj_t *parent, const char *placeholder, void (*submit)(const char *text));
/** The same for a text area with several lines, which the caller made: gives it the focus and the keys. Its parent makes room for the keyboard. */
void eos_ui_text_area(lv_obj_t *area);
/** Handles a key for the text field that has the focus. @return false when there is none, or the key isn't for it */
bool eos_ui_text_field_key(eos_key_t key);
/** Closes the on-screen keyboard and stops sending keys to the text field, as its screen goes away. */
void eos_ui_text_field_leave(void);
