/*
 * M5Stack faces: a keyboard, a gamepad or a calculator, all at I2C address 0x08.
 *
 * A face pulls its IRQ line low when it has data, and answers any read with one byte. The keyboard and
 * the calculator send the code of the key, then 0. The gamepad always sends the state of its 8 buttons, 0 for
 * a button that is down. That difference is what tells it apart.
 */
#include "eos_face.h"
#include "eos_keymap.h"
#include "eos.h"
#include "eos_board.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"

#define FACE_ADDRESS 0x08
#define FACE_HZ 100000
#define TIMEOUT_MS 20
#define PROBE_PERIOD_US 2000000
#define REPEAT_DELAY_US 400000
#define REPEAT_PERIOD_US 120000

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_device;
static eos_face_t s_selected = EOS_FACE_AUTO;
static volatile eos_face_t s_type = EOS_FACE_NONE;
static volatile uint8_t s_pad;
static volatile eos_face_monitor_t s_monitor;
static int64_t s_next_probe, s_next_repeat;

static const char *const s_type_names[] = { "auto", "keyboard", "calculator", "gamepad" };

eos_face_t eos_face_type(void) { return s_type; }
eos_face_t eos_face_selected(void) { return s_selected; }
uint8_t eos_gamepad_state(void) { return s_pad; }
void eos_face_monitor(eos_face_monitor_t callback) { s_monitor = callback; }

esp_err_t eos_face_select(eos_face_t type)
{
    s_selected = type;
    s_pad = 0;
    s_type = EOS_FACE_NONE;     /* looked for again by the next poll */
    s_next_probe = 0;
    return eos_config_set("face", s_type_names[type]);
}

void eos_face_feed(uint8_t code)
{
    eos_key_t key = eos_keymap_translate(code, s_selected == EOS_FACE_CALCULATOR ? EOS_FACE_CALCULATOR : EOS_FACE_KEYBOARD);
    eos_face_monitor_t monitor = s_monitor;
    if (monitor) monitor(code, key);
    else eos_key_send(key);
}

static void send_pad_keys(uint8_t buttons)
{
    static const eos_key_t keys[8] = {
        EOS_KEY_UP, EOS_KEY_DOWN, EOS_KEY_LEFT, EOS_KEY_RIGHT, EOS_KEY_OK, EOS_KEY_BACK, EOS_KEY_SELECT, EOS_KEY_START,
    };
    for (int i = 0; i < 8; i++) {
        if (buttons & (1 << i)) eos_key_send(keys[i]);
    }
}

static void update_pad(uint8_t state)
{
    const uint8_t directions = EOS_PAD_UP | EOS_PAD_DOWN | EOS_PAD_LEFT | EOS_PAD_RIGHT;
    const uint8_t pressed = state & ~s_pad;
    const int64_t now = esp_timer_get_time();
    if (pressed) {
        send_pad_keys(pressed);
        s_next_repeat = now + REPEAT_DELAY_US;
    } else if ((state & directions) && now >= s_next_repeat) {
        send_pad_keys(state & directions);
        s_next_repeat = now + REPEAT_PERIOD_US;
    }
    s_pad = state;
}

static bool read_byte(uint8_t *out) { return i2c_master_receive(s_device, out, 1, TIMEOUT_MS) == ESP_OK; }

static void find_face(void)
{
    const int64_t now = esp_timer_get_time();
    if (now < s_next_probe) return;
    s_next_probe = now + PROBE_PERIOD_US;
    uint8_t first, second;
    if (i2c_master_probe(s_bus, FACE_ADDRESS, TIMEOUT_MS) != ESP_OK) return;
    if (!read_byte(&first) || !read_byte(&second)) return;
    if (s_selected != EOS_FACE_AUTO) s_type = s_selected;
    /* A keyboard has nothing left to say on the second read, or at most the end of an Enter */
    else s_type = first == second && first != 0 ? EOS_FACE_GAMEPAD : EOS_FACE_KEYBOARD;
}

void eos_face_poll(void)
{
    if (!s_device) return;
    if (s_type == EOS_FACE_NONE) {
        find_face();
        return;
    }
    const bool is_pad = s_type == EOS_FACE_GAMEPAD;
    uint8_t byte;
    if (!is_pad && gpio_get_level(eos_board()->face_irq) != 0) {
        /* Idle. Check now and then that it is still there, so that another face can take its place. */
        const int64_t now = esp_timer_get_time();
        if (now < s_next_probe) return;
        s_next_probe = now + PROBE_PERIOD_US;
        if (i2c_master_probe(s_bus, FACE_ADDRESS, TIMEOUT_MS) != ESP_OK) s_type = EOS_FACE_NONE;
        return;
    }
    if (!read_byte(&byte)) {
        s_type = EOS_FACE_NONE;
        s_pad = 0;
        return;
    }
    if (is_pad) update_pad(~byte);
    else if (byte != 0 && byte != 0xFF) eos_face_feed(byte);
}

esp_err_t eos_face_init(void)
{
    const eos_board_t *board = eos_board();
    char text[16];
    if (eos_config_get("face", text, sizeof(text)) == ESP_OK) {
        for (int i = 0; i < 4; i++) {
            if (strcmp(text, s_type_names[i]) == 0) s_selected = i;
        }
    }
    if (board->face_sda < 0) return ESP_OK;
    gpio_config_t irq = { .pin_bit_mask = 1ULL << board->face_irq, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    esp_err_t err = gpio_config(&irq);
    if (err != ESP_OK) return err;
    /* Without a face, each probe would log an error */
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    const i2c_master_bus_config_t bus = {
        .i2c_port = -1,
        .sda_io_num = board->face_sda,
        .scl_io_num = board->face_scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    err = i2c_new_master_bus(&bus, &s_bus);
    if (err != ESP_OK) return err;
    const i2c_device_config_t device = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = FACE_ADDRESS, .scl_speed_hz = FACE_HZ };
    return i2c_master_bus_add_device(s_bus, &device, &s_device);
}
