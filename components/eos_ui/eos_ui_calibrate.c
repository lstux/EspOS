/* Calibration of a resistive touch screen: a cross to touch near each corner. */
#include "eos_ui_priv.h"
#include "eos_ui_text.h"
#include "eos_board.h"
#include "eos_gfx.h"

#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MARGIN 20
#define SAMPLES 10
#define SAMPLE_MS 20            /* the panel is read this often */
#define TIMEOUT_MS 60000        /* nobody is there: the interface comes back */
#define ATTEMPTS 3

static void draw_cross(int x, int y, eos_color_t color)
{
    eos_gfx_line(x - 10, y, x + 10, y, color);
    eos_gfx_line(x, y - 10, x, y + 10, color);
    eos_gfx_circle(x, y, 5, color);
}

/* In the middle, on as many lines as it takes */
static void draw_message(const char *text)
{
    const int line_height = eos_gfx_text_height(EOS_FONT_TEXT);
    int y = eos_gfx_height() / 2 - line_height;
    eos_gfx_fill(0, 0, eos_gfx_width(), eos_gfx_height(), EOS_BLACK);
    while (*text) {
        char line[96];
        strlcpy(line, text, sizeof(line));
        char *space;
        while (eos_gfx_text_width(line, EOS_FONT_TEXT) > eos_gfx_width() - 8 && (space = strrchr(line, ' '))) *space = '\0';
        eos_gfx_text((eos_gfx_width() - eos_gfx_text_width(line, EOS_FONT_TEXT)) / 2, y, line, EOS_FONT_TEXT, EOS_WHITE, EOS_BLACK);
        y += line_height;
        text += strlen(line);
        while (*text == ' ') text++;
    }
}

/* @return false when it takes too long */
static bool wait_touch(bool down)
{
    int x, y;
    for (int ms = 0; ms < TIMEOUT_MS; ms += SAMPLE_MS) {
        if (eos_touch_raw(&x, &y) == down) return true;
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    return false;
}

/* The average of a touch that lasts long enough */
static bool read_point(int out[2])
{
    while (wait_touch(true)) {
        int sum[2] = { 0 }, count = 0, x, y;
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS * 2));       /* the pressure is still low */
        while (count < SAMPLES && eos_touch_raw(&x, &y)) {
            sum[0] += x;
            sum[1] += y;
            count++;
            vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
        }
        if (count < SAMPLES) continue;
        out[0] = sum[0] / SAMPLES;
        out[1] = sum[1] / SAMPLES;
        return true;
    }
    return false;
}

static esp_err_t ask_corners(void)
{
    const int right = eos_gfx_width() - 1 - MARGIN, bottom = eos_gfx_height() - 1 - MARGIN;
    const int corners[4][2] = { { MARGIN, MARGIN }, { right, MARGIN }, { MARGIN, bottom }, { right, bottom } };
    int raw[4][2];
    for (int i = 0; i < 4; i++) {
        draw_cross(corners[i][0], corners[i][1], EOS_WHITE);
        if (!wait_touch(false) || !read_point(raw[i])) return ESP_ERR_TIMEOUT;
        draw_cross(corners[i][0], corners[i][1], EOS_BLACK);
    }
    if (!wait_touch(false)) return ESP_ERR_TIMEOUT;
    return eos_touch_calibrate(raw, MARGIN);
}

static void calibrate_task(void *arg)
{
    if (eos_gfx_begin() == ESP_OK) {
        draw_message(TXT_TOUCH_CROSSES);
        for (int i = 0; i < ATTEMPTS && ask_corners() == ESP_ERR_INVALID_RESPONSE; i++) draw_message(TXT_TOUCH_CROSSES_AGAIN);
        eos_gfx_end();
    }
    vTaskDelete(NULL);
}

void eos_ui_calibrate(void)
{
    if (eos_touch_can_calibrate()) xTaskCreate(calibrate_task, "calibrate", 4096, NULL, 3, NULL);
}

static int cmd_calibrate(int argc, char **argv)
{
    printf("Touch the crosses on the screen.\n");
    eos_ui_calibrate();
    return 0;
}

esp_err_t eos_ui_calibrate_start(void)
{
    if (!eos_touch_can_calibrate()) return ESP_OK;
    const int button = eos_board()->buttons[1];
    if (eos_touch_needs_calibration() || (button >= 0 && gpio_get_level(button) == 0)) eos_ui_calibrate();
    const esp_console_cmd_t command = { .command = "calibrate", .help = "Calibrate the touch screen", .func = cmd_calibrate };
    return esp_console_cmd_register(&command);
}
