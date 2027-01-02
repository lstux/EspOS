#include "eos_ui_priv.h"
#include "eos_audio.h"
#include "eos_ui_text.h"
#include "eos_display.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <time.h>

/* ---- Lists ---- */

lv_obj_t *eos_ui_list(lv_obj_t *parent)
{
    lv_obj_t *list = lv_obj_create(parent);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(list, eos_ui_px(8), 0);
    lv_obj_set_style_pad_row(list, eos_ui_px(4), 0);
    return list;
}

/* A list is as wide as the screen, unless it was given a width in pixels */
int eos_ui_list_width(const lv_obj_t *list)
{
    const int32_t width = lv_obj_get_style_width(list, 0);
    return width > 0 && !LV_COORD_IS_PCT(width) ? width : eos_ui_content_width();
}

lv_obj_t *eos_ui_button(lv_obj_t *list, const char *icon, const char *text, const char *detail, lv_event_cb_t clicked, void *data)
{
    lv_obj_t *button = lv_button_create(list);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(button, eos_ui_px(12), 0);
    lv_obj_set_style_pad_ver(button, eos_ui_px(detail ? 4 : 9), 0);
    lv_obj_set_style_radius(button, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_text_color(button, EOS_COLOR_ON_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_color(button, EOS_COLOR_ACCENT, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(button, EOS_COLOR_ON_ACCENT, LV_STATE_PRESSED);
    lv_obj_t *image = lv_label_create(button);
    lv_label_set_text(image, icon);
    lv_obj_align(image, LV_ALIGN_LEFT_MID, 0, 0);
    const int line = lv_font_get_line_height(eos_ui_layout()->text);
    for (int i = 0; i < (detail ? 2 : 1); i++) {
        lv_obj_t *label = lv_label_create(button);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(label, eos_ui_list_width(list) - eos_ui_px(66), line);
        lv_obj_set_pos(label, eos_ui_px(26), i * line);
        lv_label_set_text(label, i ? detail : text);
        if (i) lv_obj_set_style_opa(label, LV_OPA_70, 0);
    }
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, data);
    return button;
}

void eos_ui_button_set_detail(lv_obj_t *button, const char *detail) { lv_label_set_text(lv_obj_get_child(button, 2), detail); }

lv_obj_t *eos_ui_text(lv_obj_t *list, const char *text)
{
    lv_obj_t *label = lv_label_create(list);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_color(label, EOS_COLOR_MUTED, 0);
    lv_obj_set_style_pad_all(label, eos_ui_px(6), 0);
    lv_label_set_text(label, text);
    return label;
}

/* ---- Icons ---- */

#define GRID_PADDING eos_ui_px(8)

int eos_ui_icon_columns(int width) { return LV_MAX((width - 2 * GRID_PADDING) / eos_ui_layout()->cell_width, 1); }

int eos_ui_icon_height(void) { return eos_ui_layout()->icon_size + 2 + lv_font_get_line_height(eos_ui_layout()->text) + 8; }

lv_obj_t *eos_ui_icon_grid(lv_obj_t *parent, int width)
{
    lv_obj_t *grid = lv_obj_create(parent);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, width, LV_SIZE_CONTENT);
    lv_obj_set_user_data(grid, (void *)(intptr_t)((width - 2 * GRID_PADDING) / eos_ui_icon_columns(width)));
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_hor(grid, GRID_PADDING, 0);
    lv_obj_set_style_pad_row(grid, 2, 0);
    return grid;
}

lv_obj_t *eos_ui_icon(lv_obj_t *grid, const char *icon, const lv_font_t *font, lv_color_t color, const char *badge, const char *name,
                      lv_event_cb_t clicked, void *data)
{
    const int size = eos_ui_layout()->icon_size;
    lv_obj_t *cell = lv_button_create(grid);
    lv_obj_remove_style_all(cell);
    lv_obj_set_size(cell, (intptr_t)lv_obj_get_user_data(grid), eos_ui_icon_height());
    lv_obj_set_style_pad_ver(cell, 4, 0);
    lv_obj_set_style_radius(cell, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(cell, EOS_COLOR_TEXT, 0);
    lv_obj_set_style_bg_opa(cell, LV_OPA_30, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(cell, LV_OPA_30, LV_STATE_PRESSED);

    lv_obj_t *disc = lv_obj_create(cell);
    lv_obj_remove_style_all(disc);
    lv_obj_set_clickable(disc, false);      /* the touch is for the whole cell */
    lv_obj_set_size(disc, size, size);
    lv_obj_align(disc, LV_ALIGN_TOP_MID, 0, 0);
    const bool huge = eos_ui_layout()->level == EOS_UI_HUGE;
    lv_obj_set_style_radius(disc, huge ? size * 3 / 10 : LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(disc, huge ? lv_color_lighten(color, LV_OPA_20) : color, 0);
    if (huge) {
        lv_obj_set_style_bg_grad_color(disc, lv_color_darken(color, LV_OPA_20), 0);
        lv_obj_set_style_bg_grad_dir(disc, LV_GRAD_DIR_VER, 0);
    }
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
    lv_obj_t *image = lv_label_create(disc);
    lv_obj_set_style_text_font(image, font, 0);
    lv_obj_set_style_text_color(image, lv_color_white(), 0);
    lv_label_set_text(image, icon);
    lv_obj_center(image);
    if (badge) {
        lv_obj_t *corner = lv_label_create(cell);
        lv_label_set_text(corner, badge);
        lv_obj_align(corner, LV_ALIGN_TOP_MID, size / 2, 0);
    }

    lv_obj_add_event_cb(cell, clicked, LV_EVENT_CLICKED, data);
    if (!name) return cell;
    lv_obj_t *label = lv_label_create(cell);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(label, lv_pct(100), lv_font_get_line_height(eos_ui_layout()->text));
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, size + 2);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, name);
    return cell;
}

/* ---- What several screens show ---- */

static bool local_time(struct tm *out)
{
    const time_t now = time(NULL);
    localtime_r(&now, out);
    return out->tm_year >= 124;     /* 2024: the clock starts in 1970 */
}

bool eos_ui_time(char *out, size_t size, const char *format)
{
    struct tm now;
    return local_time(&now) && strftime(out, size, format, &now) > 0;
}

bool eos_ui_date(char *out, size_t size)
{
    static const char *const days[] = TXT_DAY_NAMES;
    static const char *const months[] = TXT_MONTH_NAMES;
    struct tm now;
    if (!local_time(&now)) return false;
    TXT_DATE(out, size, days[now.tm_wday], now.tm_mday, months[now.tm_mon]);
    return true;
}

void eos_ui_wifi_summary(char *out, size_t size)
{
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    if (wifi.state == EOS_WIFI_CONNECTED) snprintf(out, size, "%s", wifi.ssid);
    else if (wifi.state == EOS_WIFI_CONNECTING) snprintf(out, size, TXT_CONNECTING);
    else if (wifi.ap_active) snprintf(out, size, "%s", wifi.ap_ssid);
    else snprintf(out, size, TXT_OFFLINE);
}

int eos_ui_next_brightness(void)
{
    static const int steps[] = { 10, 25, 50, 75, 100 };
    int next = steps[0];
    for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
        if (steps[i] > eos_display_brightness()) {
            next = steps[i];
            break;
        }
    }
    eos_display_set_brightness(next);
    return eos_display_brightness();
}

static void slider_moved(lv_event_t *event)
{
    lv_obj_t *slider = lv_event_get_current_target(event);
    void (*set)(int, bool) = (void (*)(int, bool))lv_event_get_user_data(event);
    const int value = lv_slider_get_value(slider);
    lv_label_set_text_fmt(lv_obj_get_child(lv_obj_get_parent(slider), 2), "%d %%", value);
    set(value, lv_event_get_code(event) == LV_EVENT_RELEASED);
}

/* OK on the line, with the keys: a step up, and back to the least after 100 %. A finger uses the slider. */
static void slider_stepped(lv_event_t *event)
{
    if (eos_ui_touching()) return;
    lv_obj_t *row = lv_event_get_current_target(event), *slider = lv_obj_get_child(row, 1);
    void (*set)(int, bool) = (void (*)(int, bool))lv_event_get_user_data(event);
    const int now = lv_slider_get_value(slider);
    const int value = now >= 100 ? lv_slider_get_min_value(slider) : LV_MIN((now / 25 + 1) * 25, 100);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_label_set_text_fmt(lv_obj_get_child(row, 2), "%d %%", value);
    set(value, true);
}

lv_obj_t *eos_ui_slider(lv_obj_t *parent, const char *icon, int least, int value, void (*set)(int percent, bool keep))
{
    lv_obj_t *row = lv_button_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), eos_ui_px(44));
    lv_obj_set_style_radius(row, eos_ui_px(12), 0);
    lv_obj_set_style_bg_color(row, EOS_COLOR_SURFACE, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(row, eos_ui_px(12), 0);
    lv_obj_set_style_pad_column(row, eos_ui_px(16), 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_style_border_color(row, EOS_COLOR_ACCENT, 0);
    lv_obj_set_style_border_width(row, eos_ui_px(3), LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(row, slider_stepped, LV_EVENT_CLICKED, (void *)set);

    lv_obj_t *image = lv_label_create(row);
    lv_label_set_text(image, icon);
    lv_obj_set_width(image, eos_ui_px(16));

    lv_obj_t *slider = lv_slider_create(row);
    lv_group_remove_obj(slider);
    lv_obj_set_flex_grow(slider, 1);
    lv_obj_set_height(slider, eos_ui_px(8));
    lv_obj_set_ext_click_area(slider, eos_ui_px(14));          /* a finger is larger than the bar */
    lv_obj_set_style_bg_color(slider, EOS_COLOR_MUTED, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_50, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, EOS_COLOR_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider, EOS_COLOR_ACCENT, LV_PART_KNOB);
    lv_obj_set_style_pad_all(slider, eos_ui_px(7), LV_PART_KNOB);
    lv_slider_set_range(slider, least, 100);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, slider_moved, LV_EVENT_VALUE_CHANGED, (void *)set);
    lv_obj_add_event_cb(slider, slider_moved, LV_EVENT_RELEASED, (void *)set);

    lv_obj_t *text = lv_label_create(row);
    lv_label_set_text_fmt(text, "%d %%", value);
    lv_obj_set_width(text, eos_ui_px(40));
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_RIGHT, 0);
    return row;
}

static void set_brightness(int percent, bool keep)
{
    if (keep) eos_display_set_brightness(percent);
    else eos_display_preview_brightness(percent);
}

#if CONFIG_EOS_AUDIO
static void set_volume(int percent, bool keep)
{
    if (keep) eos_audio_set_volume(percent);
    else eos_audio_preview_volume(percent);
}
#endif

void eos_ui_sliders(lv_obj_t *parent)
{
    /* Not down to 0: the screen would be dark, with the slider on it */
    eos_ui_slider(parent, LV_SYMBOL_EYE_OPEN, 10, eos_display_brightness(), set_brightness);
#if CONFIG_EOS_AUDIO
    if (eos_audio_present()) eos_ui_slider(parent, LV_SYMBOL_VOLUME_MAX, 0, eos_audio_volume(), set_volume);
#endif
}
