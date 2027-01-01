#include "eos_term.h"
#include "eos_display.h"
#include "eos_ui_priv.h"

#include <stdlib.h>
#include <string.h>

#define LINES 100
#define CELL_WIDTH s_cell_width
#define CELL_HEIGHT eos_term_line_height()

static int s_cell_width;        /* pixels */

int eos_term_line_height(void) { return lv_font_get_line_height(eos_ui_layout()->mono) + 1; }

/* Latin-1, one byte per cell. A ring: s_first is the oldest line. */
static char *s_cells;
static int s_first, s_count = 1;
static int s_column;
static int s_view;              /* lines between the end of the text and the bottom of the view */
static lv_obj_t *s_object;

static int s_columns;           /* as many as the display is wide */

static char *line_at(int index) { return s_cells + (s_first + index) % LINES * s_columns; }

static int visible_rows(void) { return s_object ? lv_obj_get_height(s_object) / CELL_HEIGHT : 1; }

static int top_line(void)
{
    int top = s_count - visible_rows() - s_view;
    return top > 0 ? top : 0;
}

static void new_line(void)
{
    if (s_count < LINES) s_count++;
    else s_first = (s_first + 1) % LINES;
    memset(line_at(s_count - 1), ' ', s_columns);
    s_column = 0;
}

static void clear(void)
{
    s_first = 0;
    s_count = 1;
    s_column = 0;
    memset(line_at(0), ' ', s_columns);
}

static void put_char(unsigned char c)
{
    if (s_column == s_columns) new_line();
    line_at(s_count - 1)[s_column++] = c;
}

/* Of the escape codes, only "clear the screen" is done. The others are dropped. */
static void put_byte(unsigned char c)
{
    static enum { TEXT, ESCAPE, SEQUENCE } state;
    static unsigned char lead, parameter;
    if (state == ESCAPE) {
        state = c == '[' ? SEQUENCE : TEXT;
        parameter = 0;
        return;
    }
    if (state == SEQUENCE) {
        if (c >= '0' && c <= '9') parameter = c;
        if (c < 0x40) return;
        if (c == 'J' && parameter == '2') clear();
        state = TEXT;
        return;
    }
    if ((c & 0xC0) == 0x80) {       /* the rest of a UTF-8 character */
        if (lead == 0xC2 || lead == 0xC3) put_char((lead & 0x03) << 6 | (c & 0x3F));
        else if (lead) put_char('?');
        lead = 0;
        return;
    }
    lead = c >= 0xC0 ? c : 0;
    if (lead) return;
    switch (c) {
        case '\033': state = ESCAPE; break;
        case '\n': new_line(); break;
        case '\r': s_column = 0; break;
        case '\b':
            if (s_column > 0) {
                s_column--;
            } else if (s_count > 1) {       /* back over a line that was cut at the right edge */
                s_count--;
                s_column = s_columns - 1;
            }
            break;
        case '\t':
            do put_char(' '); while (s_column % 8 && s_column < s_columns);
            break;
        default:
            if (c >= 0x20 && c < 0x7F) put_char(c);
    }
}

void eos_term_write(const char *text, size_t len)
{
    eos_display_lock();
    while (len--) put_byte(*text++);
    s_view = 0;
    if (s_object) lv_obj_invalidate(s_object);
    eos_display_unlock();
}

void eos_term_scroll(int lines)
{
    const int max = s_count > visible_rows() ? s_count - visible_rows() : 0;
    s_view += lines;
    if (s_view > max) s_view = max;
    if (s_view < 0) s_view = 0;
    if (s_object) lv_obj_invalidate(s_object);
}

static void draw(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(s_object, &area);
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = eos_ui_layout()->mono;
    dsc.color = EOS_COLOR_TEXT;
    dsc.text_local = 1;         /* LVGL draws later: it needs its own copy */
    const int top = top_line();
    const int rows = visible_rows();
    for (int row = 0; row < rows && top + row < s_count; row++) {
        lv_area_t line = { area.x1, area.y1 + row * CELL_HEIGHT, area.x2, area.y1 + (row + 1) * CELL_HEIGHT - 1 };
        if (line.y2 < layer->_clip_area.y1 || line.y1 > layer->_clip_area.y2) continue;
        const char *cells = line_at(top + row);
        char text[s_columns * 2 + 1];
        size_t len = 0;
        int last = s_columns - 1;
        while (last >= 0 && cells[last] == ' ') last--;
        for (int i = 0; i <= last; i++) {
            const unsigned char c = cells[i];
            if (c >= 0x80) text[len++] = 0xC0 | c >> 6;
            text[len++] = c >= 0x80 ? 0x80 | (c & 0x3F) : c;
        }
        text[len] = '\0';
        if (len) {
            dsc.text = text;
            lv_draw_label(layer, &dsc, &line);
        }
        if (top + row == s_count - 1 && s_column < s_columns) {
            lv_draw_rect_dsc_t cursor;
            lv_draw_rect_dsc_init(&cursor);
            cursor.bg_color = EOS_COLOR_ACCENT;
            const int x = line.x1 + s_column * CELL_WIDTH;
            const lv_area_t box = { x, line.y1 + 1, x + CELL_WIDTH - 1, line.y2 - 1 };
            lv_draw_rect(layer, &cursor, &box);
        }
    }
}

static void deleted(lv_event_t *event)
{
    /* The next one may already be there, as LVGL deletes the old screen later */
    if (lv_event_get_target(event) == s_object) s_object = NULL;
}

lv_obj_t *eos_term_create(lv_obj_t *parent)
{
    s_object = lv_obj_create(parent);
    lv_obj_remove_style_all(s_object);
    lv_obj_set_size(s_object, lv_pct(100), lv_pct(100));
    lv_obj_add_event_cb(s_object, draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_object, deleted, LV_EVENT_DELETE, NULL);
    lv_obj_update_layout(s_object);
    s_view = 0;
    return s_object;
}

esp_err_t eos_term_init(void)
{
    s_cell_width = lv_font_get_glyph_width(eos_ui_layout()->mono, '0', 0);
    s_columns = lv_display_get_horizontal_resolution(NULL) / CELL_WIDTH;
    s_cells = malloc(LINES * s_columns);
    if (!s_cells) return ESP_ERR_NO_MEM;
    clear();
    return ESP_OK;
}
