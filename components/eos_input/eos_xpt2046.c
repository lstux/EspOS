/* XPT2046, the controller of resistive touch screens */
#include "eos_xpt2046.h"
#include "eos_board.h"

#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"

#define HOST SPI2_HOST
#define CLOCK_HZ (2 * 1000 * 1000)
#define SAMPLES 3

/* Each command is read while the next one is sent. These leave the pen interrupt on. */
#define READ_X 0x90
#define READ_Y 0xD0

static spi_device_handle_t s_device;

esp_err_t eos_xpt2046_init(void)
{
    const eos_board_t *board = eos_board();
    const spi_bus_config_t bus = {
        .mosi_io_num = board->touch_spi.mosi, .miso_io_num = board->touch_spi.miso, .sclk_io_num = board->touch_spi.sclk,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
    };
    esp_err_t err = spi_bus_initialize(HOST, &bus, SPI_DMA_DISABLED);
    if (err != ESP_OK) return err;
    const spi_device_interface_config_t device = {
        .mode = 0, .clock_speed_hz = CLOCK_HZ, .spics_io_num = board->touch_spi.cs, .queue_size = 1,
    };
    err = spi_bus_add_device(HOST, &device, &s_device);
    if (err != ESP_OK) return err;
    const gpio_config_t irq = { .pin_bit_mask = 1ULL << board->touch_spi.irq, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE };
    return gpio_config(&irq);
}

static bool touched(void) { return gpio_get_level(eos_board()->touch_spi.irq) == 0; }

/* Drops the reading that is the furthest from the others */
static int best_average(const int v[SAMPLES])
{
    const int ab = abs(v[0] - v[1]), ac = abs(v[0] - v[2]), bc = abs(v[1] - v[2]);
    if (ab <= ac && ab <= bc) return (v[0] + v[1]) / 2;
    return ac <= bc ? (v[0] + v[2]) / 2 : (v[1] + v[2]) / 2;
}

bool eos_xpt2046_read(int *x, int *y)
{
    if (!s_device || !touched()) return false;
    /* The first pair is thrown away: the panel needs time to settle */
    enum { PAIRS = SAMPLES + 1, SIZE = PAIRS * 4 + 1 };
    uint8_t out[SIZE] = { 0 }, in[SIZE];
    for (int i = 0; i < PAIRS; i++) {
        out[i * 4] = READ_X;
        out[i * 4 + 2] = READ_Y;
    }
    spi_transaction_t transfer = { .length = SIZE * 8, .tx_buffer = out, .rx_buffer = in };
    if (spi_device_polling_transmit(s_device, &transfer) != ESP_OK) return false;
    int xs[SAMPLES], ys[SAMPLES];
    for (int i = 0; i < SAMPLES; i++) {
        /* 12 bits, after one bit of waiting */
        const uint8_t *pair = in + (i + 1) * 4;
        xs[i] = (pair[1] << 8 | pair[2]) >> 3 & 0xFFF;
        ys[i] = (pair[3] << 8 | pair[4]) >> 3 & 0xFFF;
    }
    *x = best_average(xs);
    *y = best_average(ys);
    return touched();           /* the finger may have left during the readings */
}
