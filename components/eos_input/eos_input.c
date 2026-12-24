#include "eos_input.h"
#include "eos_board.h"
#include "eos_face.h"
#include "eos_keymap.h"
#include "eos_touch.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define POLL_MS 10
/* The left button's pin (GPIO 39) has short false lows while WiFi is on: a press must last 3 polls */
#define STABLE_POLLS 3
#define TOUCH_POLLS 2
#define LONG_PRESS_POLLS 60
#define REPEAT_DELAY_POLLS 40
#define REPEAT_PERIOD_POLLS 12

enum { LEFT, MIDDLE, RIGHT, BUTTON_COUNT };

typedef struct {
    bool down;
    bool long_sent;
    bool navigate;              /* a long press is back, home or recent apps */
    bool repeats;
    uint8_t unstable;           /* polls in a row that differ from "down" */
    uint16_t held;              /* polls since it went down */
} button_t;

static QueueHandle_t s_keys;
static volatile bool s_grabbed;
static volatile bool s_navigate;

bool eos_key_read(eos_key_t *key, uint32_t timeout_ms)
{
    return s_keys && xQueueReceive(s_keys, key, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void eos_key_send(eos_key_t key)
{
    if (s_keys && key != EOS_KEY_NONE) xQueueSend(s_keys, &key, 0);
}

void eos_key_grab(bool grab)
{
    if (grab) eos_input_start();        /* a standalone app has no one else to do it */
    if (s_keys && grab != s_grabbed) xQueueReset(s_keys);
    s_grabbed = grab;
}

bool eos_key_grabbed(void) { return s_grabbed; }

void eos_buttons_navigate(bool navigate) { s_navigate = navigate; }

static void poll_button(int index, bool low)
{
    static const eos_key_t short_keys[] = { EOS_KEY_PREV, EOS_KEY_OK, EOS_KEY_NEXT };
    static const eos_key_t long_keys[] = { EOS_KEY_BACK, EOS_KEY_START, EOS_KEY_SELECT };
    const bool alone = eos_board()->buttons[LEFT] < 0;     /* it goes with a touch screen, which does the rest */
    static button_t buttons[BUTTON_COUNT];
    button_t *b = &buttons[index];
    if (low != b->down) {
        if (++b->unstable < STABLE_POLLS) return;
        b->down = low;
        if (low) {
            b->held = 0;
            b->long_sent = false;
            b->navigate = s_navigate && !s_grabbed;
            b->repeats = !b->navigate && index != MIDDLE;
        }
        /* With a second function for a long press, the first one has to wait for the release */
        if (low ? b->repeats : !b->repeats && !b->long_sent) eos_key_send(alone && b->navigate ? EOS_KEY_START : short_keys[index]);
    }
    b->unstable = 0;
    if (!b->down) return;
    b->held++;
    if (!b->repeats) {
        if (b->held >= LONG_PRESS_POLLS && !b->long_sent) {
            b->long_sent = true;
            eos_key_send(!b->navigate ? EOS_KEY_BACK : alone ? EOS_KEY_SELECT : long_keys[index]);
        }
    } else if (b->held >= REPEAT_DELAY_POLLS && (b->held - REPEAT_DELAY_POLLS) % REPEAT_PERIOD_POLLS == 0) {
        eos_key_send(short_keys[index]);
    }
}

static void input_task(void *arg)
{
    const eos_board_t *board = eos_board();
    uint32_t polls = 0;
    while (true) {
        for (int i = 0; i < BUTTON_COUNT; i++) {
            if (board->buttons[i] >= 0) poll_button(i, gpio_get_level(board->buttons[i]) == 0);
        }
        eos_face_poll();
        if (++polls % TOUCH_POLLS == 0) eos_touch_poll();
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

esp_err_t eos_input_start(void)
{
    const eos_board_t *board = eos_board();
    const bool has_inputs = board->buttons[MIDDLE] >= 0 || board->face_irq >= 0 || board->touch;
    if (s_keys || (!has_inputs && board->display.kind == EOS_DISPLAY_NONE)) return ESP_OK;
    s_keys = xQueueCreate(32, sizeof(eos_key_t));
    if (!s_keys) return ESP_ERR_NO_MEM;
    eos_keymap_load();
    for (int i = 0; i < BUTTON_COUNT; i++) {
        if (board->buttons[i] < 0) continue;
        /* The input-only pins of the ESP32 have no internal pull-up: the board has its own */
        const gpio_config_t config = {
            .pin_bit_mask = 1ULL << board->buttons[i], .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_IS_VALID_OUTPUT_GPIO(board->buttons[i]) ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        };
        esp_err_t err = gpio_config(&config);
        if (err != ESP_OK) return err;
    }
    esp_err_t err = eos_face_init();
    if (err == ESP_OK) err = eos_touch_init();
    if (err != ESP_OK || !has_inputs) return err;
    return xTaskCreate(input_task, "input", 3072, NULL, 6, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
