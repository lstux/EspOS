/* The pointer of a Bluetooth mouse */
#include "eos_input.h"
#include "eos_board.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define HIDE_AFTER_US (10 * 1000000LL)

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static int s_x = -1, s_y, s_wheel;
static uint8_t s_buttons;
static int64_t s_last;

static int limit(int value, int size) { return value < 0 ? 0 : value >= size ? size - 1 : value; }

void eos_mouse_report(int dx, int dy, int wheel, uint8_t buttons)
{
    const int width = eos_board()->display.width, height = eos_board()->display.height;
    const bool in_app = eos_key_grabbed();
    portENTER_CRITICAL(&s_mux);
    if (s_x < 0) {
        s_x = width / 2;
        s_y = height / 2;
    }
    s_x = limit(s_x + dx, width);
    s_y = limit(s_y + dy, height);
    if (!in_app) s_wheel += wheel;
    const uint8_t pressed = buttons & ~s_buttons;
    s_buttons = buttons;
    if (dx || dy || wheel || pressed) s_last = esp_timer_get_time();
    portEXIT_CRITICAL(&s_mux);

    if (pressed & EOS_MOUSE_RIGHT) eos_key_send(EOS_KEY_BACK);
    if (pressed & EOS_MOUSE_MIDDLE) eos_key_send(EOS_KEY_START);
    if (!in_app) return;
    if (pressed & EOS_MOUSE_LEFT) eos_key_send(EOS_KEY_OK);
    if (wheel) eos_key_send(wheel > 0 ? EOS_KEY_UP : EOS_KEY_DOWN);
}

bool eos_mouse_read(int *x, int *y, bool *down)
{
    portENTER_CRITICAL(&s_mux);
    *x = s_x;
    *y = s_y;
    *down = s_buttons & EOS_MOUSE_LEFT;
    const bool active = s_x >= 0 && s_last && esp_timer_get_time() - s_last < HIDE_AFTER_US;
    portEXIT_CRITICAL(&s_mux);
    return active;
}

int eos_mouse_wheel(void)
{
    portENTER_CRITICAL(&s_mux);
    const int wheel = s_wheel;
    s_wheel = 0;
    portEXIT_CRITICAL(&s_mux);
    return wheel;
}
