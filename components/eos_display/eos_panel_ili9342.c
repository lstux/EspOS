/*
 * ILI9342C, 320 x 240, of the M5Stack Core. The start-up sequence and the way to tell the panels with
 * inverted colours come from M5GFX (https://github.com/m5stack/M5GFX, Panel_ILI9342.hpp and M5GFX.cpp),
 * part of LovyanGFX, FreeBSD licence.
 */
#include "eos_panel.h"
#include "eos_board.h"

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_io.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define PIXEL_HZ (40 * 1000 * 1000)

static const char *TAG = "eos_panel";
static esp_lcd_panel_io_handle_t s_io;
static SemaphoreHandle_t s_sent;
static bool s_sending;

typedef struct { uint8_t command, size; uint8_t data[15]; } step_t;

static const step_t s_steps[] = {
    { 0xC8, 3, { 0xFF, 0x93, 0x42 } },          /* opens the manufacturer's commands */
    { 0xC0, 2, { 0x12, 0x12 } },
    { 0xC1, 1, { 0x03 } },
    { 0xC5, 1, { 0xF2 } },
    { 0xB0, 1, { 0xE0 } },
    { 0xF6, 3, { 0x01, 0x00, 0x00 } },
    { 0xE0, 15, { 0x00, 0x0C, 0x11, 0x04, 0x11, 0x08, 0x37, 0x89, 0x4C, 0x06, 0x0C, 0x0A, 0x2E, 0x34, 0x0F } },
    { 0xE1, 15, { 0x00, 0x0B, 0x11, 0x05, 0x13, 0x09, 0x33, 0x67, 0x48, 0x07, 0x0E, 0x0B, 0x2E, 0x33, 0x0F } },
    { 0xB6, 4, { 0x08, 0x82, 0x1D, 0x04 } },
    { LCD_CMD_MADCTL, 1, { LCD_CMD_BGR_BIT } },
    { LCD_CMD_COLMOD, 1, { 0x55 } },            /* 16 bits per pixel */
};

/* Some panels need their colours inverted: they hold the reset line high */
static bool reset_panel(int pin)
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

esp_err_t eos_panel_ili9342_init(lv_display_t *display)
{
    const eos_board_t *board = eos_board();
    s_sent = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE(s_sent, ESP_ERR_NO_MEM, TAG, "semaphore");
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

    const bool inverted = reset_panel(board->display.reset);
    for (size_t i = 0; i < sizeof(s_steps) / sizeof(s_steps[0]); i++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, s_steps[i].command, s_steps[i].data, s_steps[i].size), TAG, "setup");
    }
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, inverted ? LCD_CMD_INVON : LCD_CMD_INVOFF, NULL, 0), TAG, "setup");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, LCD_CMD_SLPOUT, NULL, 0), TAG, "setup");
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, LCD_CMD_DISPON, NULL, 0), TAG, "setup");

    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565_SWAPPED);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_flush_wait_cb(display, wait_flush);
    eos_panel_write = write_pixels;
    eos_panel_wait = wait_sent;
    eos_panel_swapped = true;
    return ESP_OK;
}
