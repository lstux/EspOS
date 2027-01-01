/*
 * Touch screen: CST826 of the Open Nextion boards, GT911 of the Guition ones, XPT2046 of the T-HMI, or simulated touches in the emulator. There
 * they go through a made-up resistive panel, to test the calibration.
 */
#include "eos_touch.h"
#include "eos.h"
#include "eos_board.h"
#include "eos_gt911.h"
#include "eos_input.h"
#include "eos_touch_calibration.h"
#include "eos_turn.h"
#include "eos_xpt2046.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define CST826_ADDRESS 0x15
#define CST826_HZ 400000
#define TIMEOUT_MS 10
#define SWIPE_PIXELS 30
#define LONG_TOUCH_MS 600

typedef struct { int16_t x, y; bool down; } touch_t;

static i2c_master_dev_handle_t s_device;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static touch_t s_touch, s_raw, s_simulated;
static eos_touch_calibration_t s_calibration;
static bool s_calibrated;       /* by the user */
static bool s_for_app;          /* until the finger leaves the screen */

/* ---- Orientation ---- */

/* The panels and their calibration are in the pixels of the landscape image, whose left side is at the top in portrait */
static touch_t from_landscape(touch_t touch)
{
    if (!eos_screen_portrait()) return touch;
    return (touch_t){ eos_board()->display.height - 1 - touch.y, touch.x, touch.down };
}

static touch_t to_landscape(touch_t touch)
{
    if (!eos_screen_portrait()) return touch;
    return (touch_t){ touch.y, eos_board()->display.height - 1 - touch.x, touch.down };
}

/* ---- Calibration of the resistive panels ---- */

#define CALIBRATION_KEY "touch_cal"

bool eos_touch_can_calibrate(void) { return eos_board()->touch == EOS_TOUCH_XPT2046 || eos_board()->touch == EOS_TOUCH_QEMU; }
bool eos_touch_needs_calibration(void) { return eos_board()->touch == EOS_TOUCH_XPT2046 && !s_calibrated; }

static void load_calibration(void)
{
    char text[48];
    int swap;
    eos_touch_calibration_t c;
    if (eos_config_get(CALIBRATION_KEY, text, sizeof(text)) == ESP_OK
        && sscanf(text, "%d %d %d %d %d", &swap, &c.left, &c.right, &c.top, &c.bottom) == 5 && c.left != c.right && c.top != c.bottom) {
        c.swap = swap;
        s_calibration = c;
        s_calibrated = true;
        return;
    }
    /* A guess for the XPT2046, exact for the emulator */
    if (eos_board()->touch == EOS_TOUCH_XPT2046) s_calibration = (eos_touch_calibration_t){ true, 280, 3860, 340, 3860 };
    else s_calibration = (eos_touch_calibration_t){ true, 200, 200 + 8 * (eos_board()->display.width - 1), 4000, 4000 - 8 * (eos_board()->display.height - 1) };
}

esp_err_t eos_touch_calibrate(const int raw[4][2], int margin)
{
    /* The corners in the order of the landscape image, so that the calibration holds in both orientations */
    static const uint8_t turned[4] = { 1, 3, 0, 2 };
    int corners[4][2];
    for (int i = 0; i < 4; i++) memcpy(corners[i], raw[eos_screen_portrait() ? turned[i] : i], sizeof(corners[i]));
    eos_touch_calibration_t c;
    if (!eos_touch_solve(corners, margin, eos_board()->display.width, eos_board()->display.height, &c)) return ESP_ERR_INVALID_RESPONSE;
    portENTER_CRITICAL(&s_mux);
    s_calibration = c;
    portEXIT_CRITICAL(&s_mux);
    s_calibrated = true;
    char text[48];
    snprintf(text, sizeof(text), "%d %d %d %d %d", c.swap, c.left, c.right, c.top, c.bottom);
    return eos_config_set(CALIBRATION_KEY, text);
}

bool eos_touch_raw(int *x, int *y)
{
    portENTER_CRITICAL(&s_mux);
    const touch_t raw = s_raw;
    portEXIT_CRITICAL(&s_mux);
    *x = raw.x;
    *y = raw.y;
    return raw.down;
}

/* ---- Panels ---- */

esp_err_t eos_touch_init(void)
{
    if (eos_touch_can_calibrate()) load_calibration();
    if (eos_board()->touch == EOS_TOUCH_XPT2046) return eos_xpt2046_init();
    if (eos_board()->touch == EOS_TOUCH_GT911) return eos_gt911_init();
    if (eos_board()->touch != EOS_TOUCH_CST826) return ESP_OK;
    i2c_master_bus_handle_t bus;
    esp_err_t err = eos_board_i2c(&bus);
    if (err != ESP_OK) return err;
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = CST826_ADDRESS, .scl_speed_hz = CST826_HZ,
    };
    return i2c_master_bus_add_device(bus, &config, &s_device);
}

static touch_t read_cst826(void)
{
    touch_t touch = { 0 };
    const uint8_t first = 0x02;     /* number of fingers, then X and Y of the first one on 12 bits each */
    uint8_t data[5];
    if (!s_device || i2c_master_transmit_receive(s_device, &first, 1, data, sizeof(data), TIMEOUT_MS) != ESP_OK) return touch;
    if ((data[0] & 0x0F) == 0) return touch;
    /* The panel counts in portrait */
    const eos_board_t *board = eos_board();
    touch.x = (data[3] & 0x0F) << 8 | data[4];
    touch.y = board->display.height - 1 - ((data[1] & 0x0F) << 8 | data[2]);
    touch.down = touch.x < board->display.width && touch.y >= 0;
    return from_landscape(touch);
}

static touch_t read_gt911(void)
{
    int x, y;
    if (!eos_gt911_read(&x, &y) || !eos_turn_from_panel(eos_turn_board(), x, y, &x, &y)) return (touch_t){ 0 };
    return (touch_t){ x, y, true };
}

static touch_t read_resistive(void)
{
    touch_t raw = { 0 };
    int x, y;
    if (eos_board()->touch == EOS_TOUCH_XPT2046) {
        raw.down = eos_xpt2046_read(&x, &y);
        if (raw.down) raw = (touch_t){ x, y, true };
    } else {
        portENTER_CRITICAL(&s_mux);
        const touch_t finger = to_landscape(s_simulated);
        portEXIT_CRITICAL(&s_mux);
        if (finger.down) raw = (touch_t){ 4000 - 8 * finger.y, 200 + 8 * finger.x, true };
    }
    portENTER_CRITICAL(&s_mux);
    s_raw = raw;
    const eos_touch_calibration_t calibration = s_calibration;
    portEXIT_CRITICAL(&s_mux);
    if (!raw.down) return raw;
    eos_touch_convert(&calibration, raw.x, raw.y, eos_board()->display.width, eos_board()->display.height, &x, &y);
    return from_landscape((touch_t){ x, y, true });
}

static touch_t s_second;       /* another finger, on the panels that tell */
static volatile bool s_keep_pointer;

void eos_touch_keep_pointer(bool keep) { s_keep_pointer = keep; }

static void send_to_app(eos_key_t key)
{
    if (eos_key_grabbed()) eos_key_send(key);       /* the app can end before the finger leaves */
}

/* For apps made for buttons */
static void to_keys(const touch_t *touch)
{
    static touch_t from;        /* down: a touch is under way */
    static int64_t since;
    static bool done;           /* this touch already gave a key */
    if (touch->down && !from.down) {
        from = *touch;
        since = esp_timer_get_time();
        done = false;
    } else if (touch->down) {
        const int dx = touch->x - from.x, dy = touch->y - from.y;
        if (abs(dx) >= SWIPE_PIXELS || abs(dy) >= SWIPE_PIXELS) {
            if (abs(dx) > abs(dy)) send_to_app(dx > 0 ? EOS_KEY_RIGHT : EOS_KEY_LEFT);
            else send_to_app(dy > 0 ? EOS_KEY_DOWN : EOS_KEY_UP);
            from = *touch;      /* the finger can go on in another direction */
            done = true;
        } else if (!done && esp_timer_get_time() - since > LONG_TOUCH_MS * 1000) {
            send_to_app(EOS_KEY_BACK);
            done = true;
        }
    } else if (from.down) {
        if (!done) send_to_app(EOS_KEY_OK);
        from.down = false;
    }
}

void eos_touch_poll(void)
{
    if (!eos_board()->touch) return;
    touch_t touch = eos_touch_can_calibrate() ? read_resistive() : eos_board()->touch == EOS_TOUCH_GT911 ? read_gt911() : read_cst826();
    touch_t second = { 0 };
    int x2, y2;
    if (eos_board()->touch == EOS_TOUCH_GT911 && eos_gt911_second(&x2, &y2) && eos_turn_from_panel(eos_turn_board(), x2, y2, &x2, &y2)) {
        second = (touch_t){ x2, y2, true };
    }
    portENTER_CRITICAL(&s_mux);
    s_second = second;
    if (!touch.down && eos_board()->touch != EOS_TOUCH_QEMU) touch = s_simulated;
    const bool pressed = touch.down && !s_touch.down;
    if (pressed) s_for_app = eos_key_grabbed() && !s_keep_pointer;
    s_touch = touch;
    const bool for_app = s_for_app;
    portEXIT_CRITICAL(&s_mux);
    if (for_app) to_keys(&touch);
}

static bool read_touch(int *x, int *y, bool for_interface)
{
    portENTER_CRITICAL(&s_mux);
    const touch_t touch = s_touch;
    const bool mine = !for_interface || !s_for_app;
    portEXIT_CRITICAL(&s_mux);
    if (!touch.down || !mine) return false;
    *x = touch.x;
    *y = touch.y;
    return true;
}

bool eos_touch_read(int *x, int *y) { return read_touch(x, y, false); }

bool eos_touch_read_second(int *x, int *y)
{
    portENTER_CRITICAL(&s_mux);
    const touch_t touch = s_second;
    portEXIT_CRITICAL(&s_mux);
    if (!touch.down) return false;
    *x = touch.x;
    *y = touch.y;
    return true;
}
bool eos_touch_pointer(int *x, int *y) { return read_touch(x, y, true); }

static void simulate(touch_t touch)
{
    portENTER_CRITICAL(&s_mux);
    s_simulated = touch;
    portEXIT_CRITICAL(&s_mux);
}

void eos_touch_simulate(int x1, int y1, int x2, int y2, int duration_ms)
{
    const int steps = duration_ms / 20 + 1;
    for (int i = 0; i <= steps; i++) {
        simulate((touch_t){ x1 + (x2 - x1) * i / steps, y1 + (y2 - y1) * i / steps, true });
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    simulate((touch_t){ 0 });
    vTaskDelay(pdMS_TO_TICKS(60));
}
