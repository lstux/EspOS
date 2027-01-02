#include "eos_gt911.h"
#include "eos_board.h"

#include <stdint.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define I2C_HZ 400000
#define TIMEOUT_MS 10
#define STATUS 0x814E           /* bit 7: new data, bits 0 to 3: number of fingers. Then the first finger, 8 bytes. */
#define SEARCH_PERIOD_US 1000000
/* The chip measures every 10 ms or so. Without news for this long, the finger has gone and we missed it. */
#define SILENCE_US 200000

static i2c_master_dev_handle_t s_device;

static void set(int pin, int level)
{
    gpio_reset_pin(pin);
    gpio_set_level(pin, level);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

/* The level of the interrupt line during the reset chooses the address: low for 0x5D */
esp_err_t eos_gt911_init(void)
{
    const eos_board_t *board = eos_board();
    if (board->touch_reset >= 0) {
        if (board->touch_irq >= 0) set(board->touch_irq, 0);
        set(board->touch_reset, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level(board->touch_reset, 1);
        vTaskDelay(pdMS_TO_TICKS(10));
        if (board->touch_irq >= 0) {
            gpio_set_direction(board->touch_irq, GPIO_MODE_INPUT);
            gpio_set_pull_mode(board->touch_irq, GPIO_FLOATING);
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    i2c_master_bus_handle_t bus;
    return eos_board_i2c(&bus);
}

/* Some chips answer late, and at the other address when the interrupt line is not connected */
static bool find(void)
{
    static int64_t next;
    if (s_device) return true;
    if (esp_timer_get_time() < next) return false;
    next = esp_timer_get_time() + SEARCH_PERIOD_US;
    i2c_master_bus_handle_t bus;
    if (eos_board_i2c(&bus) != ESP_OK) return false;
    static const uint8_t addresses[] = { 0x5D, 0x14 };
    for (int i = 0; i < 2; i++) {
        if (i2c_master_probe(bus, addresses[i], TIMEOUT_MS) != ESP_OK) continue;
        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addresses[i], .scl_speed_hz = I2C_HZ,
        };
        return i2c_master_bus_add_device(bus, &config, &s_device) == ESP_OK;
    }
    return false;
}

static struct { int x, y; bool down; } s_second;

bool eos_gt911_second(int *x, int *y)
{
    *x = s_second.x;
    *y = s_second.y;
    return s_second.down;
}

bool eos_gt911_read(int *x, int *y)
{
    static struct { int x, y; bool down; int64_t at; } last;
    static const uint8_t status[] = { STATUS >> 8, STATUS & 0xFF };
    static const uint8_t taken[] = { STATUS >> 8, STATUS & 0xFF, 0 };
    if (!find()) return false;
    uint8_t data[14];           /* status, then 8 bytes a finger: its number, X then Y, low byte first */
    if (i2c_master_transmit_receive(s_device, status, sizeof(status), data, sizeof(data), TIMEOUT_MS) == ESP_OK && (data[0] & 0x80)) {
        last.down = (data[0] & 0x0F) != 0;
        if (last.down) {
            last.x = data[3] << 8 | data[2];
            last.y = data[5] << 8 | data[4];
        }
        s_second.down = (data[0] & 0x0F) > 1;
        if (s_second.down) {
            s_second.x = data[11] << 8 | data[10];
            s_second.y = data[13] << 8 | data[12];
        }
        last.at = esp_timer_get_time();
        i2c_master_transmit(s_device, taken, sizeof(taken), TIMEOUT_MS);
    } else if (esp_timer_get_time() - last.at > SILENCE_US) {
        last.down = s_second.down = false;
    }
    *x = last.x;
    *y = last.y;
    return last.down;
}
