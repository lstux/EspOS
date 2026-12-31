/* The pins that the board leaves free: their state, and what they do. As with the gpio command, a restart frees them all. */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_gpio.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_pin = -1;                  /* the one that was opened last */
static lv_obj_t *s_list;                /* only used while its screen is shown */
static lv_obj_t *s_state;
static int s_error_seconds;             /* how long an error still hides the state */

static void describe(int pin, char *out, size_t size)
{
    static const char *const modes[] = { TXT_GPIO_BUSY, TXT_GPIO_FREE, TXT_GPIO_INPUT, TXT_GPIO_PULL_UP, TXT_GPIO_PULL_DOWN, TXT_GPIO_OUTPUT };
    eos_gpio_info_t info;
    eos_gpio_get(pin, &info);
    if (info.mode == EOS_GPIO_PWM) snprintf(out, size, TXT_GPIO_PWM_STATE, info.duty, (unsigned)info.frequency);
    else if (info.mode >= EOS_GPIO_INPUT) snprintf(out, size, TXT_GPIO_LEVEL, modes[info.mode], info.level ? TXT_GPIO_HIGH : TXT_GPIO_LOW);
    else snprintf(out, size, "%s", info.mode == EOS_GPIO_FREE && info.input_only ? TXT_GPIO_FREE_INPUT_ONLY : modes[info.mode]);
}

static void set_text(lv_obj_t *label, const char *text)
{
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void show_error(esp_err_t err)
{
    s_error_seconds = 5;
    set_text(s_state, err == ESP_ERR_NO_MEM ? TXT_GPIO_TOO_MANY_PWM
                    : err == ESP_ERR_INVALID_ARG ? TXT_GPIO_BAD_PWM
                    : err == ESP_ERR_INVALID_STATE ? TXT_GPIO_BUSY : esp_err_to_name(err));
}

/* ---- PWM ---- */

static const eos_screen_t s_pwm_screen;
static bool s_typing_frequency;

static bool pwm_now(eos_gpio_info_t *info)
{
    if (eos_gpio_get(s_pin, info) == ESP_OK && info->mode == EOS_GPIO_PWM) return true;
    eos_ui_gpio_pin();                  /* changed elsewhere: by a command, an app or the web page */
    return false;
}

static void submit_value(const char *text)
{
    char number[16];
    strlcpy(number, text, sizeof(number));
    char *comma = strchr(number, ','), *end;
    if (comma) *comma = '.';
    const float value = strtof(number, &end);
    eos_gpio_info_t info;
    if (!pwm_now(&info)) return;
    esp_err_t err = ESP_ERR_INVALID_ARG;
    if (end != number && !*end) {
        if (!s_typing_frequency) err = eos_gpio_pwm(s_pin, value, info.frequency);
        else if (value >= EOS_GPIO_FREQ_MIN && value <= EOS_GPIO_FREQ_MAX) err = eos_gpio_pwm(s_pin, info.duty, value);
    }
    if (err == ESP_OK) {
        eos_ui_show(&s_pwm_screen);
        return;
    }
    /* The pin was freed to change its frequency: back to what worked */
    if (err != ESP_ERR_INVALID_ARG) eos_gpio_pwm(s_pin, info.duty, info.frequency);
    show_error(err);
}

static void build_value(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    s_state = eos_ui_text(list, s_typing_frequency ? TXT_GPIO_FREQUENCY_HINT : TXT_GPIO_DUTY_HINT);
    lv_obj_t *field = eos_ui_text_field(list, "", submit_value);
    lv_obj_set_width(field, lv_pct(100));
    eos_gpio_info_t info;
    eos_gpio_get(s_pin, &info);
    char text[16];
    snprintf(text, sizeof(text), "%g", s_typing_frequency ? (double)info.frequency : (double)info.duty);
    lv_textarea_set_text(field, text);
}

static void show_pwm(void) { eos_ui_show(&s_pwm_screen); }

static void type_value(lv_event_t *event)
{
    static const eos_screen_t duty = { .title = TXT_GPIO_DUTY, .pane = EOS_PANE_GPIO, .build = build_value, .back = show_pwm };
    static const eos_screen_t frequency = { .title = TXT_GPIO_FREQUENCY, .pane = EOS_PANE_GPIO, .build = build_value, .back = show_pwm };
    s_typing_frequency = lv_event_get_user_data(event) != NULL;
    eos_ui_show(s_typing_frequency ? &frequency : &duty);
}

static void refresh_pwm(void)
{
    eos_gpio_info_t info;
    if (!pwm_now(&info)) return;
    char text[24];
    snprintf(text, sizeof(text), "%g %%", info.duty);
    set_text(lv_obj_get_child(lv_obj_get_child(s_list, 2), 2), text);
    snprintf(text, sizeof(text), "%u Hz", (unsigned)info.frequency);
    set_text(lv_obj_get_child(lv_obj_get_child(s_list, 3), 2), text);
}

static void change_duty(lv_event_t *event)
{
    eos_gpio_info_t info;
    if (!pwm_now(&info)) return;
    const float duty = info.duty + (intptr_t)lv_event_get_user_data(event);
    eos_gpio_pwm(s_pin, LV_CLAMP(0, duty, 100), info.frequency);
    refresh_pwm();
}

static void build_pwm(lv_obj_t *content)
{
    s_list = eos_ui_list(content);
    eos_ui_button(s_list, LV_SYMBOL_PLUS, "10 %", NULL, change_duty, (void *)(intptr_t)10);
    eos_ui_button(s_list, LV_SYMBOL_MINUS, "10 %", NULL, change_duty, (void *)(intptr_t)-10);
    eos_ui_button(s_list, LV_SYMBOL_EDIT, TXT_GPIO_DUTY, "", type_value, NULL);
    eos_ui_button(s_list, LV_SYMBOL_EDIT, TXT_GPIO_FREQUENCY, "", type_value, (void *)1);
    eos_gpio_info_t info;
    if (eos_gpio_get(s_pin, &info) == ESP_OK && info.mode == EOS_GPIO_PWM) refresh_pwm();
}

static const eos_screen_t s_pwm_screen = { .title = "PWM", .pane = EOS_PANE_GPIO, .build = build_pwm, .refresh = refresh_pwm, .back = eos_ui_gpio_pin };

/* ---- One pin ---- */

typedef enum { DO_HIGH, DO_LOW, DO_PWM, DO_INPUT, DO_PULL_UP, DO_PULL_DOWN, DO_FREE } action_t;

static bool is_current(action_t action, const eos_gpio_info_t *info)
{
    switch (action) {
        case DO_HIGH: return info->mode == EOS_GPIO_OUTPUT && info->level;
        case DO_LOW: return info->mode == EOS_GPIO_OUTPUT && !info->level;
        case DO_PWM: return info->mode == EOS_GPIO_PWM;
        case DO_INPUT: return info->mode == EOS_GPIO_INPUT;
        case DO_PULL_UP: return info->mode == EOS_GPIO_INPUT_PULL_UP;
        case DO_PULL_DOWN: return info->mode == EOS_GPIO_INPUT_PULL_DOWN;
        default: return info->mode == EOS_GPIO_FREE;
    }
}

static void refresh_pin(void)
{
    if (s_error_seconds > 0) {
        s_error_seconds--;
    } else {
        char text[64];
        describe(s_pin, text, sizeof(text));
        set_text(s_state, text);
    }
    eos_gpio_info_t info;
    eos_gpio_get(s_pin, &info);
    for (uint32_t i = 0; i < lv_obj_get_child_count(s_list); i++) {
        lv_obj_t *button = lv_obj_get_child(s_list, i);
        set_text(lv_obj_get_child(button, 0), is_current((uintptr_t)lv_obj_get_user_data(button), &info) ? LV_SYMBOL_OK : "");
    }
}

static void act(lv_event_t *event)
{
    esp_err_t err;
    eos_gpio_info_t info;
    switch ((action_t)(uintptr_t)lv_event_get_user_data(event)) {
        case DO_HIGH: err = eos_gpio_write(s_pin, 1); break;
        case DO_LOW: err = eos_gpio_write(s_pin, 0); break;
        case DO_INPUT: err = eos_gpio_input(s_pin, EOS_GPIO_INPUT); break;
        case DO_PULL_UP: err = eos_gpio_input(s_pin, EOS_GPIO_INPUT_PULL_UP); break;
        case DO_PULL_DOWN: err = eos_gpio_input(s_pin, EOS_GPIO_INPUT_PULL_DOWN); break;
        case DO_PWM:
            err = eos_gpio_get(s_pin, &info);
            /* From 0 %, so that nothing starts before the duty is chosen */
            if (err == ESP_OK && info.mode != EOS_GPIO_PWM) err = eos_gpio_pwm(s_pin, 0, EOS_GPIO_FREQ_DEFAULT);
            if (err == ESP_OK) {
                show_pwm();
                return;
            }
            break;
        default: err = eos_gpio_release(s_pin);
    }
    s_error_seconds = 0;
    refresh_pin();
    if (err != ESP_OK) show_error(err);
}

static void build_pin(lv_obj_t *content)
{
    static const struct { action_t action; const char *text; } items[] = {
        { DO_HIGH, TXT_GPIO_OUTPUT_HIGH }, { DO_LOW, TXT_GPIO_OUTPUT_LOW }, { DO_PWM, "PWM" }, { DO_INPUT, TXT_GPIO_INPUT },
        { DO_PULL_UP, TXT_GPIO_PULL_UP }, { DO_PULL_DOWN, TXT_GPIO_PULL_DOWN }, { DO_FREE, TXT_GPIO_RELEASE },
    };
    eos_gpio_info_t info;
    eos_gpio_get(s_pin, &info);
    /* The state stays above the list, which scrolls. The list comes first, for the wheel of a mouse. */
    s_list = eos_ui_list(content);
    s_state = eos_ui_text(content, "");
    const int height = lv_font_get_line_height(eos_ui_layout()->text) + 8;
    lv_obj_set_style_pad_all(s_state, 0, 0);
    lv_label_set_long_mode(s_state, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(s_state, eos_ui_content_width() - 2 * eos_ui_px(14), height - 8);
    lv_obj_set_pos(s_state, eos_ui_px(14), 2);
    lv_obj_set_size(s_list, lv_pct(100), lv_obj_get_style_height(content, 0) - height);
    lv_obj_set_y(s_list, height);
    s_error_seconds = 0;
    for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
        if (info.input_only && items[i].action != DO_INPUT && items[i].action != DO_FREE) continue;
        lv_obj_t *button = eos_ui_button(s_list, "", items[i].text, NULL, act, (void *)(uintptr_t)items[i].action);
        lv_obj_set_user_data(button, (void *)(uintptr_t)items[i].action);
        if (is_current(items[i].action, &info) && info.mode != EOS_GPIO_FREE) lv_group_focus_obj(button);
    }
    refresh_pin();
}

void eos_ui_gpio_pin(void)
{
    static char title[16];
    static const eos_screen_t screen = { .title = title, .pane = EOS_PANE_GPIO, .build = build_pin, .refresh = refresh_pin, .back = eos_ui_gpio };
    snprintf(title, sizeof(title), "GPIO %d", s_pin);
    eos_ui_show(&screen);
}

/* ---- The list ---- */

static void open_pin(lv_event_t *event)
{
    s_pin = (intptr_t)lv_event_get_user_data(event);
    eos_ui_gpio_pin();
}

static void refresh_pins(void)
{
    for (uint32_t i = 1; i < lv_obj_get_child_count(s_list); i++) {
        lv_obj_t *button = lv_obj_get_child(s_list, i);
        char text[64];
        describe((intptr_t)lv_obj_get_user_data(button), text, sizeof(text));
        set_text(lv_obj_get_child(button, 2), text);
    }
}

static void build_pins(lv_obj_t *content)
{
    s_list = eos_ui_list(content);
    eos_ui_text(s_list, TXT_GPIO_HINT);
    for (int pin = 0; pin < eos_gpio_count(); pin++) {
        eos_gpio_info_t info;
        if (eos_gpio_get(pin, &info) != ESP_OK || info.mode == EOS_GPIO_BUSY) continue;
        char name[16];
        snprintf(name, sizeof(name), "GPIO %d", pin);
        lv_obj_t *button = eos_ui_button(s_list, LV_SYMBOL_CHARGE, name, "", open_pin, (void *)(intptr_t)pin);
        lv_obj_set_user_data(button, (void *)(intptr_t)pin);
        if (pin == s_pin) lv_group_focus_obj(button);
    }
    refresh_pins();
}

void eos_ui_gpio(void)
{
    static const eos_screen_t screen = { .title = "GPIO", .pane = EOS_PANE_GPIO, .build = build_pins, .refresh = refresh_pins, .back = eos_ui_leave_settings };
    eos_ui_show(&screen);
}
