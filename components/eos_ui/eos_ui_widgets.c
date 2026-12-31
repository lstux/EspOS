#include "eos_ui_priv.h"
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
        lv_obj_set_size(label, eos_ui_content_width() - eos_ui_px(66), line);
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
