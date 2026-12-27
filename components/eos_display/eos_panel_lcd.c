/*
 * The panels: ILI9342C of the M5Stack Core, ST7796 and ST7789 of the Open Nextion boards, on SPI, and ST7789 of
 * the T-HMI, on 8 data lines. They share the same commands to receive pixels, and differ by their start-up sequence.
 */
#include "eos_panel.h"
#include "eos_board.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_io_i80.h"
#include "esp_lcd_panel_io.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

#define PIXEL_HZ (40 * 1000 * 1000)
#define PARALLEL_HZ (10 * 1000 * 1000)     /* a byte each time. The ST7789 allows 15 MHz. */

static const char *TAG = "eos_panel";
static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t s_sent;
static bool s_sending;

typedef struct { uint8_t command, size, delay_ms; uint8_t data[15]; } step_t;

#define STEP(command, delay_ms, ...) { command, sizeof((uint8_t[]){ __VA_ARGS__ }), delay_ms, { __VA_ARGS__ } }

/*
 * 320 x 240. This sequence and the way to tell the panels with inverted colours come from M5GFX
 * (https://github.com/m5stack/M5GFX, Panel_ILI9342.hpp and M5GFX.cpp), part of LovyanGFX, FreeBSD licence.
 */
static const step_t s_ili9342[] = {
    STEP(0xC8, 0, 0xFF, 0x93, 0x42),            /* opens the manufacturer's commands */
    STEP(0xC0, 0, 0x12, 0x12),
    STEP(0xC1, 0, 0x03),
    STEP(0xC5, 0, 0xF2),
    STEP(0xB0, 0, 0xE0),
    STEP(0xF6, 0, 0x01, 0x00, 0x00),
    STEP(0xE0, 0, 0x00, 0x0C, 0x11, 0x04, 0x11, 0x08, 0x37, 0x89, 0x4C, 0x06, 0x0C, 0x0A, 0x2E, 0x34, 0x0F),
    STEP(0xE1, 0, 0x00, 0x0B, 0x11, 0x05, 0x13, 0x09, 0x33, 0x67, 0x48, 0x07, 0x0E, 0x0B, 0x2E, 0x33, 0x0F),
    STEP(0xB6, 0, 0x08, 0x82, 0x1D, 0x04),
    STEP(LCD_CMD_MADCTL, 0, LCD_CMD_BGR_BIT),
    STEP(LCD_CMD_COLMOD, 0, 0x55),              /* 16 bits per pixel */
    { LCD_CMD_SLPOUT, .delay_ms = 120 },
};

/* 320 x 480, turned to landscape. Sequence of the ONX3248G035, as in HomePlanner (https://github.com/lstux/HomePlanner). */
static const step_t s_st7796[] = {
    { LCD_CMD_SLPOUT, .delay_ms = 120 },
    STEP(LCD_CMD_MADCTL, 0, LCD_CMD_MV_BIT | LCD_CMD_BGR_BIT),
    STEP(LCD_CMD_COLMOD, 0, 0x55),
    STEP(0xF0, 0, 0xC3),                        /* opens the manufacturer's commands */
    STEP(0xF0, 0, 0x96),
    STEP(0xB4, 0, 0x01),
    STEP(0xB7, 0, 0xC6),
    STEP(0xC0, 0, 0x80, 0x45),
    STEP(0xC1, 0, 0x13),
    STEP(0xC2, 0, 0xA7),
    STEP(0xC5, 0, 0x0A),
    STEP(0xE8, 0, 0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33),
    STEP(0xE0, 0, 0xD0, 0x08, 0x0F, 0x06, 0x06, 0x33, 0x30, 0x33, 0x47, 0x17, 0x13, 0x13, 0x2B, 0x31),
    STEP(0xE1, 0, 0xD0, 0x0A, 0x11, 0x0B, 0x09, 0x07, 0x2F, 0x33, 0x47, 0x38, 0x15, 0x16, 0x2C, 0x32),
    STEP(0xF0, 0, 0x3C),
    STEP(0xF0, 120, 0x69),
};

/* 240 x 320, turned to landscape. The defaults of the chip suit the ONX2432G028 and the T-HMI. */
static const step_t s_st7789[] = {
    { LCD_CMD_SLPOUT, .delay_ms = 120 },
    STEP(LCD_CMD_MADCTL, 0, LCD_CMD_MV_BIT | LCD_CMD_MX_BIT),
    STEP(LCD_CMD_COLMOD, 0, 0x55),
    { LCD_CMD_NORON, .delay_ms = 10 },
};

/* Some ILI9342C need their colours inverted: they hold the reset line high */
static bool reset_by_pin(int pin)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, GPIO_PULLDOWN_ONLY);
    esp_rom_delay_us(20);
    const bool inverted = gpio_get_level(pin) != 0;
    gpio_set_level(pin, 1);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    vTaskDelay(pdMS_TO_TICKS(120));
    return inverted;
}

static esp_err_t reset_by_expander(int output)
{
    ESP_RETURN_ON_ERROR(eos_board_expander_set(output, true), TAG, "I/O expander");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(eos_board_expander_set(output, false), TAG, "I/O expander");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(eos_board_expander_set(output, true), TAG, "I/O expander");
    vTaskDelay(pdMS_TO_TICKS(120));
    return ESP_OK;
}

static bool on_sent(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event, void *context)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_sent, &woken);
    return woken == pdTRUE;
}

/* Lets other tasks run during the transfer. A transfer that never ends must not freeze the interface. */
static void wait_sent(void)
{
    if (s_sending) xSemaphoreTake(s_sent, pdMS_TO_TICKS(200));
    s_sending = false;
}

/* The pixels must stay in place until wait_sent() */
static void start_sending(const lv_area_t *area, const uint8_t *pixels)
{
    const uint8_t columns[] = { area->x1 >> 8, area->x1, area->x2 >> 8, area->x2 };
    const uint8_t rows[] = { area->y1 >> 8, area->y1, area->y2 >> 8, area->y2 };
    wait_sent();
    xSemaphoreTake(s_sent, 0);
    esp_err_t err = esp_lcd_panel_io_tx_param(s_io, LCD_CMD_CASET, columns, sizeof(columns));
    if (err == ESP_OK) err = esp_lcd_panel_io_tx_param(s_io, LCD_CMD_RASET, rows, sizeof(rows));
    if (err == ESP_OK) err = esp_lcd_panel_io_tx_color(s_io, LCD_CMD_RAMWR, pixels, lv_area_get_size(area) * 2);
    s_sending = err == ESP_OK;
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) { start_sending(area, pixels); }

static void wait_flush(lv_display_t *display) { wait_sent(); }

static void write_pixels(const lv_area_t *area, const uint8_t *pixels)
{
    start_sending(area, pixels);
    wait_sent();
}

static esp_err_t start_spi(const eos_board_t *board)
{
    ESP_RETURN_ON_ERROR(eos_board_spi_start(), TAG, "SPI bus");
    const esp_lcd_panel_io_spi_config_t config = {
        .cs_gpio_num = board->display.cs,
        .dc_gpio_num = board->display.dc,
        .spi_mode = 0,
        .pclk_hz = PIXEL_HZ,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_sent,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)board->spi_host, &config, &s_io), TAG, "SPI device");
    return ESP_OK;
}

static esp_err_t start_parallel(const eos_board_t *board)
{
#if SOC_LCDCAM_I80_LCD_SUPPORTED
    esp_lcd_i80_bus_config_t bus_config = {
        .dc_gpio_num = board->display.dc,
        .wr_gpio_num = board->display.wr,
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .bus_width = 8,
        .max_transfer_bytes = board->display.width * 24 * 2,    /* as in eos_board_spi_start() */
    };
    for (int i = 0; i < 8; i++) bus_config.data_gpio_nums[i] = board->display.data[i];
    esp_lcd_i80_bus_handle_t bus;
    ESP_RETURN_ON_ERROR(esp_lcd_new_i80_bus(&bus_config, &bus), TAG, "parallel bus");
    const esp_lcd_panel_io_i80_config_t config = {
        .cs_gpio_num = board->display.cs,
        .pclk_hz = PARALLEL_HZ,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_sent,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .dc_levels = { .dc_cmd_level = 0, .dc_data_level = 1 },
    };
    return esp_lcd_new_panel_io_i80(bus, &config, &s_io);
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t eos_panel_lcd_init(lv_display_t *display)
{
    const eos_board_t *board = eos_board();
    s_sent = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_sent, ESP_ERR_NO_MEM, TAG, "semaphore");
    ESP_RETURN_ON_ERROR(board->display.parallel ? start_parallel(board) : start_spi(board), TAG, "bus");

    const step_t *steps;
    size_t count;
    uint8_t portrait = 0;       /* MADCTL there. The sequences set it for landscape. */
    switch (board->display.kind) {
        case EOS_DISPLAY_ST7796: steps = s_st7796; count = sizeof(s_st7796) / sizeof(step_t); portrait = LCD_CMD_MX_BIT | LCD_CMD_BGR_BIT; break;
        case EOS_DISPLAY_ST7789: steps = s_st7789; count = sizeof(s_st7789) / sizeof(step_t); break;
        default: steps = s_ili9342; count = sizeof(s_ili9342) / sizeof(step_t); break;
    }
    bool inverted = false;
    if (board->display.reset >= 0) inverted = reset_by_pin(board->display.reset);
    else if (board->expander.present) ESP_RETURN_ON_ERROR(reset_by_expander(board->expander.display_reset), TAG, "reset");
    else {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, LCD_CMD_SWRESET, NULL, 0), TAG, "reset");
        vTaskDelay(pdMS_TO_TICKS(120));
    }
    for (size_t i = 0; i < count; i++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, steps[i].command, steps[i].size ? steps[i].data : NULL, steps[i].size), TAG, "setup");
        if (steps[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(steps[i].delay_ms));
    }
    if (eos_screen_portrait()) ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, LCD_CMD_MADCTL, &portrait, 1), TAG, "setup");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, inverted ? LCD_CMD_INVON : LCD_CMD_INVOFF, NULL, 0), TAG, "setup");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, LCD_CMD_DISPON, NULL, 0), TAG, "setup");

    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565_SWAPPED);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_flush_wait_cb(display, wait_flush);
    eos_panel_write = write_pixels;
    eos_panel_wait = wait_sent;
    eos_panel_swapped = true;
    return ESP_OK;
}
