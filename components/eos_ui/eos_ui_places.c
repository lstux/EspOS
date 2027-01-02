/*
 * The icons of the huge home screen, each at its place across the pages (eos_slots.c), and moved by hand: a long
 * press starts the editing, where an icon is dragged to another place, to the next page by holding it at a side, or
 * to the bin, which removes an app of the card and hides what is part of the system.
 */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_slots.h"
#include "eos_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define KEPT "/data/home.txt"
#define MOST_ICONS 64
#define MOST_ID 160
#define TURN_MS 700             /* held at a side this long: the next page */

typedef struct {
    char id[MOST_ID];
    lv_obj_t *cell;             /* NULL when hidden */
    int slot;
    bool removable;             /* an app: its id is its file */
} place_t;

static place_t *s_places;
static int s_count, s_per_page, s_pages;
static bool s_editing, s_rebuilding;
static lv_obj_t *s_content, *s_pager, *s_dock, *s_bar, *s_bin, *s_dialog;
static void (*s_rebuild)(void);

static lv_obj_t *s_held, *s_hole;       /* the icon under the finger, and what keeps its place */
static int s_held_index, s_page_width, s_cell_width;
static uint32_t s_side_since;

/* ---- What is kept ---- */

static char *read_kept(void)
{
    char *text = calloc(1, MOST_ICONS * (MOST_ID + 8));
    if (!text) return NULL;
    FILE *file = fopen(KEPT, "r");
    if (file) {
        const size_t size = fread(text, 1, MOST_ICONS * (MOST_ID + 8) - 1, file);
        text[size] = '\0';
        fclose(file);
    }
    return text;
}

static void keep(void)
{
    const char *ids[MOST_ICONS];
    int slots[MOST_ICONS];
    for (int i = 0; i < s_count; i++) {
        ids[i] = s_places[i].id;
        slots[i] = s_places[i].slot;
    }
    char *text = malloc(MOST_ICONS * (MOST_ID + 8));
    if (!text) return;
    const size_t size = eos_slots_write(text, MOST_ICONS * (MOST_ID + 8), ids, slots, s_count);
    FILE *file = fopen(KEPT, "w");
    if (file) {
        fwrite(text, 1, size, file);
        fclose(file);
    }
    free(text);
}

/* ---- Building ---- */

void eos_ui_places_start(void)
{
    if (!s_places) s_places = calloc(MOST_ICONS, sizeof(*s_places));
    s_count = 0;
}

void eos_ui_places_add(const char *id, bool removable)
{
    if (!s_places || s_count >= MOST_ICONS || strlen(id) >= MOST_ID) return;
    place_t *p = &s_places[s_count++];
    strlcpy(p->id, id, sizeof(p->id));
    p->removable = removable;
    p->cell = NULL;
}

static void rebuild(void *unused)
{
    s_rebuilding = true;
    s_rebuild();
    s_rebuilding = false;
}

static lv_obj_t *add_spacer(lv_obj_t *grid)
{
    lv_obj_t *spacer = lv_obj_create(grid);
    lv_obj_remove_style_all(spacer);
    lv_obj_set_size(spacer, (intptr_t)lv_obj_get_user_data(grid), eos_ui_icon_height());
    lv_obj_set_clickable(spacer, false);
    if (s_editing) {            /* shows that an icon can go there */
        lv_obj_set_style_border_width(spacer, 2, 0);
        lv_obj_set_style_border_color(spacer, EOS_COLOR_TEXT, 0);
        lv_obj_set_style_border_opa(spacer, LV_OPA_20, 0);
        lv_obj_set_style_radius(spacer, eos_ui_px(12), 0);
    }
    return spacer;
}

static void drag(lv_event_t *event);

/* Launched by a short touch only, so that a long one can move it */
static void adopt(lv_obj_t *cell, int index)
{
    s_places[index].cell = cell;
    lv_obj_add_event_cb(cell, drag, LV_EVENT_ALL, (void *)(intptr_t)index);
    if (s_editing) {
        lv_obj_set_style_bg_color(cell, EOS_COLOR_TEXT, 0);
        lv_obj_set_style_bg_opa(cell, LV_OPA_10, 0);
    }
}

static lv_obj_t *add_page(int width, int height)
{
    lv_obj_t *grid = eos_ui_icon_grid(s_pager, width);
    lv_obj_set_height(grid, height);
    lv_obj_set_scrollable(grid, false);
    const int rows = height / eos_ui_icon_height();
    lv_obj_set_style_pad_row(grid, (height - rows * eos_ui_icon_height()) / LV_MAX(rows, 1), 0);
    return grid;
}

/* ---- The bar of the editing ---- */

static void done(lv_event_t *event)
{
    s_editing = false;
    lv_async_call(rebuild, NULL);
}

static void show_all(lv_event_t *event)
{
    for (int i = 0; i < s_count; i++) {
        if (s_places[i].slot == EOS_SLOT_HIDDEN) s_places[i].slot = EOS_SLOT_MOST - 1;      /* no place kept: a free one */
    }
    /* Forgets their places, so that they take the first free ones */
    const char *ids[MOST_ICONS];
    int slots[MOST_ICONS], count = 0;
    for (int i = 0; i < s_count; i++) {
        if (s_places[i].slot == EOS_SLOT_MOST - 1) continue;
        ids[count] = s_places[i].id;
        slots[count++] = s_places[i].slot;
    }
    char *text = malloc(MOST_ICONS * (MOST_ID + 8));
    if (text) {
        const size_t size = eos_slots_write(text, MOST_ICONS * (MOST_ID + 8), ids, slots, count);
        FILE *file = fopen(KEPT, "w");
        if (file) {
            fwrite(text, 1, size, file);
            fclose(file);
        }
        free(text);
    }
    lv_async_call(rebuild, NULL);
}

static lv_obj_t *bar_button(lv_obj_t *bar, const char *text, lv_event_cb_t clicked)
{
    lv_obj_t *button = lv_button_create(bar);
    lv_obj_remove_style_all(button);
    lv_obj_set_height(button, lv_pct(100));
    lv_obj_set_flex_grow(button, 1);
    lv_obj_set_style_radius(button, eos_ui_px(14), 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    if (clicked) lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return button;
}

/* Over the dock */
static void add_bar(void)
{
    if (s_bar) return;
    lv_obj_set_hidden(s_dock, true);
    const int height = eos_ui_layout()->icon_size + eos_ui_layout()->icon_size / 7 * 2, width = lv_obj_get_width(s_pager);
    s_bar = lv_obj_create(s_content);
    lv_obj_remove_style_all(s_bar);
    lv_obj_set_size(s_bar, width - eos_ui_px(16), height);
    lv_obj_set_pos(s_bar, lv_obj_get_x(s_pager) + eos_ui_px(8), lv_obj_get_style_height(s_content, 0) - height);
    lv_obj_set_flex_flow(s_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_bar, eos_ui_px(8), 0);
    lv_obj_set_scrollable(s_bar, false);
    bar_button(s_bar, TXT_PLACES_ALL, show_all);
    s_bin = bar_button(s_bar, LV_SYMBOL_TRASH "  " TXT_PLACES_BIN, NULL);
    lv_obj_set_style_bg_color(s_bin, lv_color_hex(0xa8432f), 0);
    lv_obj_set_style_text_color(s_bin, lv_color_white(), 0);
    bar_button(s_bar, LV_SYMBOL_OK "  " TXT_PLACES_DONE, done);
}

/* ---- Removing an app ---- */

static void close_dialog(void)
{
    if (s_dialog) lv_obj_delete_async(s_dialog);
    s_dialog = NULL;
}

static void refused(lv_event_t *event)
{
    close_dialog();
    lv_async_call(rebuild, NULL);
}

static void accepted(lv_event_t *event)
{
    const int i = (intptr_t)lv_event_get_user_data(event);
    unlink(s_places[i].id);
    eos_store_forget_icon(s_places[i].id);
    close_dialog();
    lv_async_call(rebuild, NULL);
}

static void ask_removal(int i)
{
    const char *slash = strrchr(s_places[i].id, '/');
    s_dialog = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_dialog);
    lv_obj_set_size(s_dialog, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_dialog, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_dialog, LV_OPA_70, 0);
    lv_obj_set_clickable(s_dialog, true);
    lv_obj_set_style_text_font(s_dialog, eos_ui_layout()->text, 0);
    lv_obj_set_style_text_color(s_dialog, EOS_COLOR_TEXT, 0);
    lv_obj_t *box = lv_obj_create(s_dialog);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, eos_ui_width() * 3 / 5, LV_SIZE_CONTENT);
    lv_obj_center(box);
    lv_obj_set_style_bg_color(box, EOS_COLOR_BACKGROUND, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, eos_ui_px(16), 0);
    lv_obj_set_style_pad_all(box, eos_ui_px(14), 0);
    lv_obj_set_style_pad_row(box, eos_ui_px(12), 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    lv_obj_t *label = lv_label_create(box);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_text_fmt(label, TXT_PLACES_REMOVE, slash ? slash + 1 : s_places[i].id);
    lv_obj_t *row = lv_obj_create(box);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), eos_ui_px(44));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, eos_ui_px(10), 0);
    bar_button(row, TXT_PLACES_CANCEL, refused);
    lv_obj_t *yes = bar_button(row, TXT_PLACES_YES, NULL);
    lv_obj_add_event_cb(yes, accepted, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_set_style_bg_color(yes, lv_color_hex(0xa8432f), 0);
    lv_obj_set_style_text_color(yes, lv_color_white(), 0);
}

/* ---- Dragging ---- */

static int page_shown(void) { return (lv_obj_get_scroll_x(s_pager) + s_page_width / 2) / LV_MAX(s_page_width, 1); }

static bool inside(const lv_obj_t *object, const lv_point_t *point)
{
    lv_area_t a;
    lv_obj_get_coords(object, &a);
    return point->x >= a.x1 && point->x <= a.x2 && point->y >= a.y1 && point->y <= a.y2;
}

static void follow(const lv_point_t *point) { lv_obj_set_pos(s_held, point->x - s_cell_width / 2, point->y - eos_ui_icon_height() / 2); }

static void pick(lv_obj_t *cell, int index)
{
    if (s_held) return;
    s_held = cell;
    s_held_index = index;
    s_side_since = 0;
    s_cell_width = lv_obj_get_width(cell);
    lv_obj_set_scroll_dir(s_pager, LV_DIR_NONE);
    lv_obj_t *grid = lv_obj_get_parent(cell);
    s_hole = add_spacer(grid);
    lv_obj_move_to_index(s_hole, lv_obj_get_index(cell));
    lv_obj_set_parent(cell, lv_layer_top());
    lv_obj_set_style_transform_scale(cell, 288, 0);         /* a little larger, lifted */
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    follow(&point);
}

static void moving(void)
{
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    follow(&point);
    lv_area_t area;
    lv_obj_get_coords(s_pager, &area);
    const int side = point.x < area.x1 + s_cell_width / 2 ? -1 : point.x > area.x2 - s_cell_width / 2 ? 1 : 0;
    if (!side) {
        s_side_since = 0;
    } else if (!s_side_since) {
        s_side_since = lv_tick_get();
    } else if (lv_tick_elaps(s_side_since) >= TURN_MS) {
        s_side_since = lv_tick_get();
        const int page = page_shown() + side;
        if (page >= 0 && page < s_pages) lv_obj_scroll_to_x(s_pager, page * s_page_width, LV_ANIM_ON);
    }
}

static void drop(void)
{
    if (!s_held) return;
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    const int i = s_held_index;
    lv_obj_delete_async(s_held);
    s_held = NULL;
    if (s_bin && inside(s_bin, &point)) {
        if (s_places[i].removable) {
            ask_removal(i);
            return;
        }
        s_places[i].slot = EOS_SLOT_HIDDEN;
    } else {
        const int page = page_shown();
        lv_obj_t *grid = lv_obj_get_child(s_pager, page);
        for (uint32_t cell = 0; grid && cell < lv_obj_get_child_count(grid); cell++) {
            if (!inside(lv_obj_get_child(grid, cell), &point)) continue;
            const int target = page * s_per_page + (int)cell;
            for (int other = 0; other < s_count; other++) {
                if (other != i && s_places[other].slot == target) s_places[other].slot = s_places[i].slot;    /* swapped */
            }
            s_places[i].slot = target;
            break;
        }
    }
    keep();
    lv_async_call(rebuild, NULL);
}

static void drag(lv_event_t *event)
{
    lv_obj_t *cell = lv_event_get_current_target(event);
    const int index = (intptr_t)lv_event_get_user_data(event);
    const lv_event_code_t code = lv_event_get_code(event);
    const bool finger = lv_indev_active() && lv_indev_get_type(lv_indev_active()) == LV_INDEV_TYPE_POINTER;
    if (code == LV_EVENT_LONG_PRESSED && finger && !s_editing) {
        s_editing = true;
        add_bar();
        pick(cell, index);
    } else if (code == LV_EVENT_PRESSED && finger && s_editing) {
        pick(cell, index);
    } else if (code == LV_EVENT_PRESSING && s_held == cell) {
        moving();
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && s_held == cell) {
        drop();
    }
}

bool eos_ui_places_editing(void) { return s_editing; }

void eos_ui_places_build(lv_obj_t *content, lv_obj_t *pager, lv_obj_t *dock, int width, int height, lv_obj_t *(*make)(lv_obj_t *grid, int index), void (*again)(void))
{
    s_content = content;
    s_pager = pager;
    s_dock = dock;
    s_rebuild = again;
    s_bar = s_bin = s_held = NULL;
    s_page_width = width;
    if (!s_places) return;
    char *kept = read_kept();
    const char *ids[MOST_ICONS];
    int slots[MOST_ICONS];
    for (int i = 0; i < s_count; i++) ids[i] = s_places[i].id;
    eos_slots_place(ids, s_count, kept ? kept : "", slots);
    free(kept);
    int last = 0;
    for (int i = 0; i < s_count; i++) {
        s_places[i].slot = slots[i];
        last = LV_MAX(last, slots[i]);
    }
    s_per_page = eos_ui_icon_columns(width) * LV_MAX(height / eos_ui_icon_height(), 1);
    s_pages = last / s_per_page + 1 + (s_editing ? 1 : 0);      /* an empty one to move to */
    for (int page = 0; page < s_pages; page++) {
        lv_obj_t *grid = add_page(width, height);
        for (int cell = 0; cell < s_per_page; cell++) {
            const int slot = page * s_per_page + cell;
            int i = 0;
            while (i < s_count && s_places[i].slot != slot) i++;
            if (i < s_count) adopt(make(grid, i), i);
            else add_spacer(grid);
        }
    }
    if (s_editing) {
        lv_obj_update_layout(content);
        add_bar();
    }
}

void eos_ui_places_leave(void)
{
    if (s_held) lv_obj_delete_async(s_held);
    s_held = NULL;
    close_dialog();
    if (!s_rebuilding) s_editing = false;
}
