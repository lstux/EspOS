/*
 * Paint: a drawing board for the touch screens. The picture is an RGB565 image in PSRAM, drawn on directly and shown
 * by an image widget, so that only the part that changed is redrawn. The brush is in eos_paint.c.
 * One level of undo: the picture is copied before each stroke. It stays when the screen is left, until the board
 * restarts. Save writes a BMP in /sd/paint, or in /data/paint when there is no SD card.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_paint.h"
#include "esp_heap_caps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define PAPER 0xFFFF
#define COLORS 9
#define SIZES 3

static const uint32_t s_palette[COLORS] = { 0x000000, 0x7F7F7F, 0xE0392D, 0xF28C28, 0xF2D22E, 0x3AA655, 0x2E7DD7, 0x8E44AD, 0x7A4B2A };

static eos_paint_t s_board;             /* stays when the screen is left */
static uint16_t *s_undo;
static lv_image_dsc_t s_dsc;
static bool s_can_undo, s_unsaved;
static int s_color, s_size = 1;
static bool s_eraser;
static char s_message[128];
static int s_message_seconds;

static lv_obj_t *s_image, *s_note, *s_swatches[COLORS], *s_sizes[SIZES], *s_eraser_button, *s_undo_button;      /* only while the screen is shown */
static bool s_drawing;
static int s_last_x, s_last_y;

/* ---- Memory ---- */

/* The picture is never larger than the display */
static size_t picture_bytes(void) { return (size_t)eos_ui_width() * eos_ui_height() * sizeof(uint16_t); }

bool eos_ui_paint_available(void)
{
    /* Two pictures, and the room that the wallpaper and the system need */
    return eos_ui_touch() && (s_board.pixels || heap_caps_get_free_size(MALLOC_CAP_SPIRAM) >= 2 * picture_bytes() + 1024 * 1024);
}

static bool make_board(int width, int height)
{
    if (s_board.pixels && s_board.width == width && s_board.height == height) return true;
    heap_caps_free(s_board.pixels);
    heap_caps_free(s_undo);
    const size_t size = (size_t)width * height * sizeof(uint16_t);
    s_board = (eos_paint_t){ heap_caps_malloc(size, MALLOC_CAP_SPIRAM), width, height };
    s_undo = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    if (!s_board.pixels || !s_undo) {
        heap_caps_free(s_board.pixels);
        heap_caps_free(s_undo);
        s_board = (eos_paint_t){ 0 };
        s_undo = NULL;
        return false;
    }
    eos_paint_fill(&s_board, PAPER);
    s_can_undo = s_unsaved = false;
    return true;
}

/* ---- Picture ---- */

static void redraw(const eos_paint_rect_t *part)
{
    if (!s_image) return;
    lv_image_cache_drop(&s_dsc);
    if (!part) {
        lv_obj_invalidate(s_image);
    } else if (part->x2 >= part->x1) {
        /* LVGL wants the area on the display, not in the image */
        lv_area_t origin;
        lv_obj_get_coords(s_image, &origin);
        const lv_area_t area = { origin.x1 + part->x1, origin.y1 + part->y1, origin.x1 + part->x2, origin.y1 + part->y2 };
        lv_obj_invalidate_area(s_image, &area);
    }
}

static void remember(void)
{
    memcpy(s_undo, s_board.pixels, (size_t)s_board.width * s_board.height * sizeof(uint16_t));
    s_can_undo = true;
}

static void stroke_to(int x, int y)
{
    const uint16_t color = s_eraser ? PAPER : eos_paint_rgb565(s_palette[s_color] >> 16, s_palette[s_color] >> 8, s_palette[s_color]);
    static const int widths[SIZES] = { 4, 10, 22 };
    const int diameter = eos_ui_px(widths[s_size]) * (s_eraser ? 2 : 1);
    const eos_paint_rect_t part = eos_paint_line(&s_board, s_last_x, s_last_y, x, y, diameter, color);
    s_last_x = x;
    s_last_y = y;
    s_unsaved = true;
    redraw(&part);
}

static void board_touched(lv_event_t *event)
{
    const lv_event_code_t code = lv_event_get_code(event);
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        s_drawing = false;
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING) return;
    lv_point_t point;
    lv_area_t area;
    lv_indev_get_point(lv_indev_active(), &point);
    lv_obj_get_coords(s_image, &area);
    const int x = point.x - area.x1, y = point.y - area.y1;
    if (code == LV_EVENT_PRESSED) {
        remember();
        s_drawing = true;
        s_last_x = x;
        s_last_y = y;
        lv_obj_set_style_bg_opa(s_undo_button, LV_OPA_COVER, 0);
    } else if (!s_drawing) {
        return;
    }
    stroke_to(x, y);
}

/* ---- Toolbar ---- */

static void show_message(const char *text)
{
    strlcpy(s_message, text, sizeof(s_message));
    s_message_seconds = 4;
    if (!s_note) return;
    lv_label_set_text(s_note, s_message);
    lv_obj_set_hidden(s_note, false);
}

static void refresh_tools(void)
{
    for (int i = 0; i < COLORS; i++) {
        lv_obj_set_style_border_width(s_swatches[i], !s_eraser && i == s_color ? eos_ui_px(4) : 0, 0);
    }
    for (int i = 0; i < SIZES; i++) lv_obj_set_style_bg_color(s_sizes[i], i == s_size ? EOS_COLOR_ACCENT : EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_color(s_eraser_button, s_eraser ? EOS_COLOR_ACCENT : EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_text_color(s_eraser_button, s_eraser ? EOS_COLOR_ON_ACCENT : EOS_COLOR_TEXT, 0);
    lv_obj_set_style_bg_opa(s_undo_button, s_can_undo ? LV_OPA_COVER : LV_OPA_50, 0);
}

static void pick_color(lv_event_t *event)
{
    s_color = (intptr_t)lv_event_get_user_data(event);
    s_eraser = false;
    refresh_tools();
}

static void pick_size(lv_event_t *event)
{
    s_size = (intptr_t)lv_event_get_user_data(event);
    refresh_tools();
}

static void toggle_eraser(lv_event_t *event)
{
    s_eraser = !s_eraser;
    refresh_tools();
}

static void undo(lv_event_t *event)
{
    if (!s_can_undo) return;
    memcpy(s_board.pixels, s_undo, (size_t)s_board.width * s_board.height * sizeof(uint16_t));
    s_can_undo = false;
    s_unsaved = true;
    redraw(NULL);
    refresh_tools();
}

static void clear(lv_event_t *event)
{
    remember();
    eos_paint_fill(&s_board, PAPER);
    s_unsaved = true;
    redraw(NULL);
    refresh_tools();
}

static const char *save_folder(void)
{
    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    for (size_t i = 0; i < count; i++) {
        if (mounts[i].mounted && strcmp(mounts[i].path, "/sd") == 0) return "/sd/paint";
    }
    return "/data/paint";
}

static bool write_bmp(const char *path)
{
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    uint8_t header[EOS_PAINT_BMP_HEADER];
    eos_paint_bmp_header(header, s_board.width, s_board.height);
    uint8_t *row = malloc(eos_paint_bmp_row_size(s_board.width));
    bool ok = row && fwrite(header, 1, sizeof(header), file) == sizeof(header);
    for (int y = s_board.height - 1; ok && y >= 0; y--) {
        const size_t size = eos_paint_bmp_row(&s_board, y, row);
        ok = fwrite(row, 1, size, file) == size;
    }
    free(row);
    ok = fclose(file) == 0 && ok;        /* the last bytes are written here */
    if (!ok) remove(path);
    return ok;
}

static void save(lv_event_t *event)
{
    const char *folder = save_folder();
    char path[96], stamp[24];
    struct stat info;
    mkdir(folder, 0777);
    if (eos_ui_time(stamp, sizeof(stamp), "%Y%m%d-%H%M%S")) {
        snprintf(path, sizeof(path), "%s/paint-%s.bmp", folder, stamp);
    } else {
        int n = 1;
        do snprintf(path, sizeof(path), "%s/paint-%03d.bmp", folder, n++); while (stat(path, &info) == 0 && n < 1000);
    }
    char text[128];
    if (write_bmp(path)) {
        s_unsaved = false;
        snprintf(text, sizeof(text), TXT_PAINT_SAVED, path);
    } else {
        snprintf(text, sizeof(text), TXT_PAINT_NOT_SAVED);
    }
    show_message(text);
}

static lv_obj_t *tool(lv_obj_t *bar, int width, int height, lv_event_cb_t clicked, intptr_t data)
{
    lv_obj_t *object = lv_button_create(bar);
    lv_group_remove_obj(object);
    lv_obj_remove_style_all(object);
    lv_obj_set_size(object, width, height);
    lv_obj_set_style_radius(object, eos_ui_px(8), 0);
    lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(object, EOS_COLOR_SURFACE, 0);
    lv_obj_add_event_cb(object, clicked, LV_EVENT_CLICKED, (void *)data);
    return object;
}

static lv_obj_t *text_tool(lv_obj_t *bar, int height, const char *text, lv_event_cb_t clicked)
{
    lv_obj_t *object = tool(bar, LV_SIZE_CONTENT, height, clicked, 0);
    lv_obj_set_style_pad_hor(object, eos_ui_px(12), 0);
    lv_obj_t *label = lv_label_create(object);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, EOS_COLOR_TEXT, 0);
    lv_obj_center(label);
    return object;
}

/* ---- Screen ---- */

static void build(lv_obj_t *content)
{
    static const int widths[SIZES] = { 4, 10, 22 };
    const eos_ui_layout_t *layout = eos_ui_layout();
    const int width = eos_ui_width(), total = lv_obj_get_style_height(content, 0);
    const int cell = layout->title_height - 2, gap = eos_ui_px(6);
    s_image = s_note = NULL;
    s_drawing = false;
    lv_obj_set_scrollable(content, false);      /* a stroke must not scroll the screen */

    lv_obj_t *bar = lv_obj_create(content);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, width, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(bar, gap, 0);
    lv_obj_set_style_pad_gap(bar, gap, 0);
    lv_obj_set_scrollable(bar, false);

    for (int i = 0; i < COLORS; i++) {
        s_swatches[i] = tool(bar, cell, cell, pick_color, i);
        lv_obj_set_style_bg_color(s_swatches[i], lv_color_hex(s_palette[i]), 0);
        lv_obj_set_style_radius(s_swatches[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(s_swatches[i], EOS_COLOR_ACCENT, 0);
    }
    for (int i = 0; i < SIZES; i++) {
        s_sizes[i] = tool(bar, cell, cell, pick_size, i);
        lv_obj_t *dot = lv_obj_create(s_sizes[i]);
        lv_obj_remove_style_all(dot);
        const int dot_size = LV_MIN(eos_ui_px(widths[i]) + 2, cell - 6);
        lv_obj_set_size(dot, dot_size, dot_size);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(dot, EOS_COLOR_TEXT, 0);
        lv_obj_set_clickable(dot, false);
        lv_obj_center(dot);
    }
    s_eraser_button = text_tool(bar, cell, TXT_PAINT_ERASER, toggle_eraser);
    s_undo_button = text_tool(bar, cell, TXT_PAINT_UNDO, undo);
    text_tool(bar, cell, TXT_PAINT_CLEAR, clear);
    text_tool(bar, cell, TXT_PAINT_SAVE, save);
    lv_obj_update_layout(bar);
    const int top = lv_obj_get_height(bar), height = total - top;

    if (height < 40 || !make_board(width, height)) {
        lv_obj_t *none = eos_ui_text(content, TXT_PAINT_NO_MEMORY);
        lv_obj_set_y(none, top);
        return;
    }
    s_dsc = (lv_image_dsc_t){
        .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = width, .h = height, .stride = width * sizeof(uint16_t) },
        .data_size = (size_t)width * height * sizeof(uint16_t), .data = (const uint8_t *)s_board.pixels,
    };
    lv_image_cache_drop(&s_dsc);
    s_image = lv_image_create(content);
    lv_image_set_src(s_image, &s_dsc);
    lv_obj_set_pos(s_image, 0, top);
    lv_obj_set_size(s_image, width, height);
    lv_obj_set_clickable(s_image, true);
    lv_obj_set_scrollable(s_image, false);
    lv_obj_add_event_cb(s_image, board_touched, LV_EVENT_ALL, NULL);

    s_note = lv_label_create(content);
    lv_obj_set_width(s_note, width - 2 * gap);
    lv_label_set_long_mode(s_note, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(s_note, EOS_COLOR_TEXT, 0);
    lv_obj_set_style_bg_color(s_note, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(s_note, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_note, eos_ui_px(8), 0);
    lv_obj_set_style_pad_all(s_note, gap, 0);
    lv_obj_align(s_note, LV_ALIGN_BOTTOM_MID, 0, -gap);
    lv_obj_set_clickable(s_note, false);
    lv_obj_set_hidden(s_note, true);
    refresh_tools();
}

static void every_second(void)
{
    if (s_message_seconds > 0 && --s_message_seconds == 0 && s_note) lv_obj_set_hidden(s_note, true);
}

static void leave(void)
{
    s_image = s_note = NULL;
    s_drawing = false;
    s_message_seconds = 0;
}

void eos_ui_paint(void)
{
    static const eos_screen_t screen = { .build = build, .refresh = every_second, .back = eos_ui_home, .leave = leave };
    eos_ui_show(&screen);
}
