#include "eos_display.h"
#include "eos.h"
#include "eos_board.h"
#include "eos_display_priv.h"
#include "eos_panel.h"
#include "eos_turn.h"

#include <stdio.h>
#include <stdlib.h>
#include "driver/ledc.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

/* One part of the screen is drawn at a time, to save RAM: this many lines in landscape, and more of the shorter ones in portrait. eos_board_spi_start() and eos_panel_lcd.c allow transfers of this size. */
#define BUFFER_LINES 24
#define TASK_STACK 7168
#define TASK_PRIORITY 4
#define DEFAULT_BRIGHTNESS 70
#define KEY_PANEL "panel"

static SemaphoreHandle_t s_lock;
static bool s_started;
static uint8_t *s_buffer;
static size_t s_buffer_size;
eos_panel_write_t eos_panel_write;
void (*eos_panel_wait)(void);
bool eos_panel_swapped;
esp_err_t (*eos_panel_frame)(const uint16_t *pixels, int columns, int rows);
void (*eos_panel_frame_wait)(void);
static int s_brightness = DEFAULT_BRIGHTNESS;

void eos_display_lock(void) { xSemaphoreTakeRecursive(s_lock, portMAX_DELAY); }
void eos_display_unlock(void) { xSemaphoreGiveRecursive(s_lock); }

uint8_t *eos_display_buffer(size_t *size)
{
    *size = s_buffer_size;
    return s_buffer;
}

static uint32_t tick_ms(void) { return esp_timer_get_time() / 1000; }

static void display_task(void *arg)
{
    while (true) {
        eos_display_lock();
        uint32_t wait = lv_timer_handler();
        eos_display_unlock();
        if (wait > 30) wait = 30;
        if (wait < 5) wait = 5;
        vTaskDelay(pdMS_TO_TICKS(wait));
    }
}

static void apply_brightness(void)
{
    if (eos_board()->display.backlight < 0) return;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, s_brightness * 255 / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

static esp_err_t start_backlight(void)
{
    char text[8];
    if (eos_config_get("brightness", text, sizeof(text)) == ESP_OK) s_brightness = atoi(text);
    if (s_brightness < 0 || s_brightness > 100) s_brightness = DEFAULT_BRIGHTNESS;
    if (eos_board()->display.backlight < 0) return ESP_OK;
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_8_BIT, .timer_num = LEDC_TIMER_0,
        .freq_hz = 20000, .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&timer);
    if (err != ESP_OK) return err;
    const ledc_channel_config_t channel = {
        .gpio_num = eos_board()->display.backlight, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0, .duty = 0,
    };
    err = ledc_channel_config(&channel);
    if (err == ESP_OK) apply_brightness();
    return err;
}

int eos_display_brightness(void) { return s_brightness; }

void eos_display_preview_brightness(int percent)
{
    if (percent < 0 || percent > 100) return;
    s_brightness = percent;
    apply_brightness();
}

esp_err_t eos_display_set_brightness(int percent)
{
    if (percent < 0 || percent > 100) return ESP_ERR_INVALID_ARG;
    s_brightness = percent;
    apply_brightness();
    char text[8];
    snprintf(text, sizeof(text), "%d", percent);
    return eos_config_set("brightness", text);
}

int eos_display_panel(void)
{
    if (eos_board()->display.kind != EOS_DISPLAY_JD9165) return 0;
    char text[4];
    return eos_config_get(KEY_PANEL, text, sizeof(text)) == ESP_OK && text[0] == '1' ? 1 : 2;
}

esp_err_t eos_display_set_panel(int panel)
{
    if (!eos_display_panel()) return ESP_ERR_NOT_SUPPORTED;
    if (panel != 1 && panel != 2) return ESP_ERR_INVALID_ARG;
    return eos_config_set(KEY_PANEL, panel == 1 ? "1" : "2");
}

static bool is_dsi(void) { return eos_board()->display.kind == EOS_DISPLAY_JD9165 || eos_board()->display.kind == EOS_DISPLAY_ST7701; }

bool eos_display_flipped(void) { return is_dsi() && eos_turn_flipped(); }

esp_err_t eos_display_set_flipped(bool flipped)
{
    if (!is_dsi()) return ESP_ERR_NOT_SUPPORTED;
    if (!s_started) return eos_turn_set_flipped(flipped);
    eos_display_lock();
    esp_err_t err = eos_turn_set_flipped(flipped);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    eos_display_unlock();
    return err;
}

esp_err_t eos_display_start(void)
{
    const eos_board_t *board = eos_board();
    if (board->display.kind == EOS_DISPLAY_NONE) return ESP_ERR_NOT_SUPPORTED;
    if (s_started) return ESP_OK;
    if (s_lock) return ESP_FAIL;            /* an earlier start failed */
    s_lock = xSemaphoreCreateRecursiveMutex();
    s_buffer_size = board->display.width * BUFFER_LINES * 2;
    s_buffer = heap_caps_malloc(s_buffer_size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_lock || !s_buffer) return ESP_ERR_NO_MEM;

    lv_init();
    lv_tick_set_cb(tick_ms);
    lv_display_t *display = lv_display_create(eos_screen_width(), eos_screen_height());
    if (!display) return ESP_ERR_NO_MEM;
    esp_err_t err = is_dsi() ? eos_panel_dsi_init(display)
                  : board->display.kind == EOS_DISPLAY_QEMU ? eos_panel_qemu_init(display) : eos_panel_lcd_init(display);
    if (err != ESP_OK) return err;
    lv_display_set_buffers(display, s_buffer, NULL, s_buffer_size, LV_DISPLAY_RENDER_MODE_PARTIAL);

    /* The first image is complete before the light comes on */
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lv_refr_now(display);
    err = start_backlight();
    if (err != ESP_OK) return err;
    s_started = xTaskCreate(display_task, "display", TASK_STACK, NULL, TASK_PRIORITY, NULL) == pdPASS;
    return s_started ? ESP_OK : ESP_ERR_NO_MEM;
}
