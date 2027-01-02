/*
 * MIPI DSI panels of the ESP32-P4 boards: JD9165 of the JC1060P470C, ST7701S of the JC4880P443C. The chip reads the image
 * from a frame in the PSRAM all the time, so showing pixels is only writing them there.
 *
 * Start-up sequences and timings: the manufacturer's (Guition), as in the mipi_dsi component of ESPHome.
 */
#include "eos_panel.h"
#include "soc/soc_caps.h"

#if SOC_MIPI_DSI_SUPPORTED
#include <string.h>
#include "driver/gpio.h"
#include "driver/ppa.h"
#include "eos_board.h"
#include "eos_display.h"
#include "eos_turn.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_ldo_regulator.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

#define PHY_LDO 3
#define PHY_MILLIVOLTS 2500

static const char *TAG = "eos_panel";
static uint16_t *s_frame;
static int s_width, s_height;           /* of the panel itself */

typedef struct { uint8_t command, size, delay_ms; uint8_t data[16]; } step_t;

#define STEP(command, delay_ms, ...) { command, sizeof((uint8_t[]){ __VA_ARGS__ }), delay_ms, { __VA_ARGS__ } }

typedef struct {
    const step_t *steps;
    size_t count;
    int lane_mbps, pixel_mhz;
    esp_lcd_video_timing_t timing;
    int other_reset;            /* a second reset pin, for documents that disagree. -1 for none. */
} panel_t;

/* JC1060P470C, first series */
static const step_t s_jd9165_v1[] = {
    STEP(0x30, 0, 0x00),
    STEP(0xF7, 0, 0x49, 0x61, 0x02, 0x00),
    STEP(0x30, 0, 0x01),
    STEP(0x04, 0, 0x0C),
    STEP(0x05, 0, 0x00),
    STEP(0x06, 0, 0x00),
    STEP(0x0B, 0, 0x11),
    STEP(0x17, 0, 0x00),
    STEP(0x20, 0, 0x04),
    STEP(0x1F, 0, 0x05),
    STEP(0x23, 0, 0x00),
    STEP(0x25, 0, 0x19),
    STEP(0x28, 0, 0x18),
    STEP(0x29, 0, 0x04),
    STEP(0x2A, 0, 0x01),
    STEP(0x2B, 0, 0x04),
    STEP(0x2C, 0, 0x01),
    STEP(0x30, 0, 0x02),
    STEP(0x01, 0, 0x22),
    STEP(0x03, 0, 0x12),
    STEP(0x04, 0, 0x00),
    STEP(0x05, 0, 0x64),
    STEP(0x0A, 0, 0x08),
    STEP(0x0B, 0, 0x0A, 0x1A, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x06, 0x08, 0x1F, 0x1D),
    STEP(0x0C, 0, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x0D, 0, 0x16, 0x1B, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x07, 0x09, 0x1E, 0x1C),
    STEP(0x0E, 0, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x0F, 0, 0x16, 0x1B, 0x0D, 0x0B, 0x0D, 0x11, 0x10, 0x1C, 0x1E, 0x09, 0x07),
    STEP(0x10, 0, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x11, 0, 0x0A, 0x1A, 0x0D, 0x0B, 0x0D, 0x11, 0x10, 0x1D, 0x1F, 0x08, 0x06),
    STEP(0x12, 0, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x14, 0, 0x00, 0x00, 0x11, 0x11),
    STEP(0x18, 0, 0x99),
    STEP(0x30, 0, 0x06),
    STEP(0x12, 0, 0x36, 0x2C, 0x2E, 0x3C, 0x38, 0x35, 0x35, 0x32, 0x2E, 0x1D, 0x2B, 0x21, 0x16, 0x29),
    STEP(0x13, 0, 0x36, 0x2C, 0x2E, 0x3C, 0x38, 0x35, 0x35, 0x32, 0x2E, 0x1D, 0x2B, 0x21, 0x16, 0x29),
    STEP(0x30, 0, 0x0A),
    STEP(0x02, 0, 0x4F),
    STEP(0x0B, 0, 0x40),
    STEP(0x12, 0, 0x3E),
    STEP(0x13, 0, 0x78),
    STEP(0x30, 0, 0x0D),
    STEP(0x0D, 0, 0x04),
    STEP(0x10, 0, 0x0C),
    STEP(0x11, 0, 0x0C),
    STEP(0x12, 0, 0x0C),
    STEP(0x13, 0, 0x0C),
    STEP(0x30, 0, 0x00),
};

/* JC1060P470C with "V2" on its label, since 2026: another glass behind the same chip */
static const step_t s_jd9165_v2[] = {
    STEP(0x30, 0, 0x00),
    STEP(0xF7, 0, 0x49, 0x61, 0x02, 0x00),
    STEP(0x30, 0, 0x01),
    STEP(0x04, 0, 0x0C),
    STEP(0x05, 0, 0x08),
    STEP(0x0B, 0, 0x11),
    STEP(0x20, 0, 0x04),
    STEP(0x1F, 0, 0x05),
    STEP(0x23, 0, 0x38),
    STEP(0x28, 0, 0x18),
    STEP(0x29, 0, 0x29),
    STEP(0x2A, 0, 0x01),
    STEP(0x2B, 0, 0x29),
    STEP(0x2C, 0, 0x01),
    STEP(0x30, 0, 0x02),
    STEP(0x00, 0, 0x05),
    STEP(0x01, 0, 0x22),
    STEP(0x02, 0, 0x08),
    STEP(0x03, 0, 0x12),
    STEP(0x04, 0, 0x16),
    STEP(0x05, 0, 0x64),
    STEP(0x06, 0, 0x00),
    STEP(0x07, 0, 0x00),
    STEP(0x08, 0, 0x78),
    STEP(0x09, 0, 0x00),
    STEP(0x0A, 0, 0x04),
    STEP(0x0B, 0, 0x16, 0x17, 0x0B, 0x0D, 0x0D, 0x0D, 0x11, 0x10, 0x07, 0x07, 0x09),
    STEP(0x0C, 0, 0x09, 0x1E, 0x1E, 0x1C, 0x1C, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x0D, 0, 0x0A, 0x05, 0x0B, 0x0D, 0x0D, 0x0D, 0x11, 0x10, 0x06, 0x06, 0x08),
    STEP(0x0E, 0, 0x08, 0x1F, 0x1F, 0x1D, 0x1D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x0F, 0, 0x0A, 0x05, 0x0D, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x1D, 0x1D, 0x1F),
    STEP(0x10, 0, 0x1F, 0x08, 0x08, 0x06, 0x06, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x11, 0, 0x16, 0x17, 0x0D, 0x0B, 0x0D, 0x0D, 0x11, 0x10, 0x1C, 0x1C, 0x1E),
    STEP(0x12, 0, 0x1E, 0x09, 0x09, 0x07, 0x07, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D),
    STEP(0x13, 0, 0x00, 0x00, 0x00, 0x00),
    STEP(0x14, 0, 0x00, 0x00, 0x41, 0x41),
    STEP(0x15, 0, 0x00, 0x00, 0x00, 0x00),
    STEP(0x17, 0, 0x00),
    STEP(0x18, 0, 0x85),
    STEP(0x19, 0, 0x06, 0x09),
    STEP(0x1A, 0, 0x05, 0x08),
    STEP(0x1B, 0, 0x0A, 0x04),
    STEP(0x26, 0, 0x00),
    STEP(0x27, 0, 0x00),
    STEP(0x30, 0, 0x06),
    STEP(0x12, 0, 0x3F, 0x25, 0x27, 0x35, 0x1D, 0x1B, 0x1B, 0x1A, 0x18, 0x0A, 0x2A, 0x21, 0x19, 0x30),
    STEP(0x13, 0, 0x3F, 0x26, 0x27, 0x35, 0x1E, 0x1C, 0x1C, 0x1A, 0x18, 0x0B, 0x2A, 0x21, 0x19, 0x30),
    STEP(0x30, 0, 0x0A),
    STEP(0x02, 0, 0x4F),
    STEP(0x0B, 0, 0x40),
    STEP(0x30, 0, 0x0D),
    STEP(0x0D, 0, 0x04),
    STEP(0x10, 0, 0x05),
    STEP(0x11, 0, 0x0C),
    STEP(0x12, 0, 0x05),
    STEP(0x13, 0, 0x0C),
    STEP(0x30, 0, 0x00),
};

/* JC4880P443C */
static const step_t s_st7701[] = {
    STEP(0xFF, 0, 0x77, 0x01, 0x00, 0x00, 0x13),
    STEP(0xEF, 0, 0x08),
    STEP(0xFF, 0, 0x77, 0x01, 0x00, 0x00, 0x10),
    STEP(0xC0, 0, 0x63, 0x00),
    STEP(0xC1, 0, 0x0D, 0x02),
    STEP(0xC2, 0, 0x10, 0x08),
    STEP(0xCC, 0, 0x10),
    STEP(0xB0, 0, 0x80, 0x09, 0x53, 0x0C, 0xD0, 0x07, 0x0C, 0x09, 0x09, 0x28, 0x06, 0xD4, 0x13, 0x69, 0x2B, 0x71),
    STEP(0xB1, 0, 0x80, 0x94, 0x5A, 0x10, 0xD3, 0x06, 0x0A, 0x08, 0x08, 0x25, 0x03, 0xD3, 0x12, 0x66, 0x6A, 0x0D),
    STEP(0xFF, 0, 0x77, 0x01, 0x00, 0x00, 0x11),
    STEP(0xB0, 0, 0x5D),
    STEP(0xB1, 0, 0x58),
    STEP(0xB2, 0, 0x87),
    STEP(0xB3, 0, 0x80),
    STEP(0xB5, 0, 0x4E),
    STEP(0xB7, 0, 0x85),
    STEP(0xB8, 0, 0x21),
    STEP(0xB9, 0, 0x10, 0x1F),
    STEP(0xBB, 0, 0x03),
    STEP(0xBC, 0, 0x00),
    STEP(0xC1, 0, 0x78),
    STEP(0xC2, 0, 0x78),
    STEP(0xD0, 0, 0x88),
    STEP(0xE0, 0, 0x00, 0x3A, 0x02),
    STEP(0xE1, 0, 0x04, 0xA0, 0x00, 0xA0, 0x05, 0xA0, 0x00, 0xA0, 0x00, 0x40, 0x40),
    STEP(0xE2, 0, 0x30, 0x00, 0x40, 0x40, 0x32, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00, 0xA0, 0x00),
    STEP(0xE3, 0, 0x00, 0x00, 0x33, 0x33),
    STEP(0xE4, 0, 0x44, 0x44),
    STEP(0xE5, 0, 0x09, 0x2E, 0xA0, 0xA0, 0x0B, 0x30, 0xA0, 0xA0, 0x05, 0x2A, 0xA0, 0xA0, 0x07, 0x2C, 0xA0, 0xA0),
    STEP(0xE6, 0, 0x00, 0x00, 0x33, 0x33),
    STEP(0xE7, 0, 0x44, 0x44),
    STEP(0xE8, 0, 0x08, 0x2D, 0xA0, 0xA0, 0x0A, 0x2F, 0xA0, 0xA0, 0x04, 0x29, 0xA0, 0xA0, 0x06, 0x2B, 0xA0, 0xA0),
    STEP(0xEB, 0, 0x00, 0x00, 0x4E, 0x4E, 0x00, 0x00, 0x00),
    STEP(0xEC, 0, 0x08, 0x01),
    STEP(0xED, 0, 0xB0, 0x2B, 0x98, 0xA4, 0x56, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xF7, 0x65, 0x4A, 0x89, 0xB2, 0x0B),
    STEP(0xEF, 0, 0x08, 0x08, 0x08, 0x45, 0x3F, 0x54),
    STEP(0xFF, 0, 0x77, 0x01, 0x00, 0x00, 0x00),
};

/*
 * The manufacturer gives 52 MHz for the JD9165. The clock is a whole division of 240 MHz: 48 is the closest one, and the
 * one that gave right colours and no bands to the author of https://github.com/pupmeister/JC1060P470C-I-W-Y.
 */
static const panel_t s_jd9165[] = {
    { s_jd9165_v1, sizeof(s_jd9165_v1) / sizeof(step_t), 750, 48, { 1024, 600, 40, 160, 160, 10, 23, 12 }, .other_reset = 5 },
    { s_jd9165_v2, sizeof(s_jd9165_v2) / sizeof(step_t), 750, 48, { 1024, 600, 24, 136, 160, 2, 21, 12 }, .other_reset = -1 },
};
static const panel_t s_st7701_panel = {
    s_st7701, sizeof(s_st7701) / sizeof(step_t), 500, 34, { 480, 800, 12, 42, 42, 2, 8, 166 }, .other_reset = -1,
};

static void write_pixels(const lv_area_t *area, const uint8_t *pixels)
{
    size_t first, count;
    eos_turn_copy(eos_turn_board(), s_frame, area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area),
                  (const uint16_t *)pixels, &first, &count);
    esp_cache_msync(s_frame + first, count * sizeof(*s_frame), ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

static void no_wait(void) {}

static SemaphoreHandle_t s_enlarged;    /* given while the accelerator has nothing to do */

static bool frame_done(ppa_client_handle_t client, ppa_event_data_t *event, void *data)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_enlarged, &woken);
    return woken == pdTRUE;
}

static void wait_frame(void)
{
    if (!s_enlarged) return;
    xSemaphoreTake(s_enlarged, portMAX_DELAY);
    xSemaphoreGive(s_enlarged);
}

/* A picture stored by columns, turned and enlarged to the frame by the pixel accelerator */
static esp_err_t draw_frame(const uint16_t *pixels, int columns, int rows)
{
    static ppa_client_handle_t ppa;
    /* Landscape panels only, as they are mounted */
    if (eos_screen_width() != s_width || s_width < s_height) return ESP_ERR_NOT_SUPPORTED;
    const int wider = columns > 0 ? s_width / columns : 0, taller = rows > 0 ? s_height / rows : 0;
    if (!wider || !taller || columns * wider != s_width || rows * taller != s_height) return ESP_ERR_INVALID_SIZE;
    if (!ppa) {
        if (!s_enlarged) {
            s_enlarged = xSemaphoreCreateBinary();
            if (!s_enlarged) return ESP_ERR_NO_MEM;
            xSemaphoreGive(s_enlarged);
        }
        const ppa_client_config_t client = { .oper_type = PPA_OPERATION_SRM };
        ESP_RETURN_ON_ERROR(ppa_register_client(&client, &ppa), TAG, "ppa");
        const ppa_event_callbacks_t callbacks = { .on_trans_done = frame_done };
        ESP_RETURN_ON_ERROR(ppa_client_register_event_callbacks(ppa, &callbacks), TAG, "ppa");
    }
    const ppa_srm_oper_config_t operation = {
        /* As stored, it is rows wide and columns high */
        .in = { .buffer = pixels, .pic_w = rows, .pic_h = columns, .block_w = rows, .block_h = columns, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .out = { .buffer = s_frame, .buffer_size = (uint32_t)s_width * s_height * sizeof(*s_frame), .pic_w = s_width, .pic_h = s_height, .srm_cm = PPA_SRM_COLOR_MODE_RGB565 },
        .rotation_angle = eos_display_flipped() ? PPA_SRM_ROTATION_ANGLE_270 : PPA_SRM_ROTATION_ANGLE_90,
        .scale_x = taller, .scale_y = wider,    /* of the picture as stored, before it is turned */
        .mode = PPA_TRANS_MODE_NON_BLOCKING,    /* the next picture can be drawn meanwhile */
    };
    xSemaphoreTake(s_enlarged, portMAX_DELAY);          /* the one before */
    const esp_err_t err = ppa_do_scale_rotate_mirror(ppa, &operation);
    if (err != ESP_OK) xSemaphoreGive(s_enlarged);
    return err;
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    write_pixels(area, pixels);
    lv_display_flush_ready(display);
}

static void reset(int pin, int other_pin)
{
    const int pins[] = { pin, other_pin };
    for (int i = 0; i < 2; i++) {
        if (pins[i] < 0) continue;
        gpio_reset_pin(pins[i]);
        gpio_set_level(pins[i], 0);
        gpio_set_direction(pins[i], GPIO_MODE_OUTPUT);
    }
    vTaskDelay(pdMS_TO_TICKS(20));
    for (int i = 0; i < 2; i++) {
        if (pins[i] >= 0) gpio_set_level(pins[i], 1);
    }
    vTaskDelay(pdMS_TO_TICKS(120));
}

static esp_err_t send_steps(esp_lcd_panel_io_handle_t io, const step_t *steps, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(io, steps[i].command, steps[i].size ? steps[i].data : NULL, steps[i].size), TAG, "setup");
        if (steps[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(steps[i].delay_ms));
    }
    return ESP_OK;
}

esp_err_t eos_panel_dsi_init(lv_display_t *display)
{
    static const step_t last[] = {
        STEP(LCD_CMD_COLMOD, 0, 0x55),          /* 16 bits per pixel */
        STEP(LCD_CMD_MADCTL, 0, 0x00),
        { LCD_CMD_INVOFF, .size = 0 },
        { LCD_CMD_SLPOUT, .delay_ms = 120 },
        { LCD_CMD_DISPON, .delay_ms = 20 },
    };
    const eos_board_t *board = eos_board();
    const panel_t *panel = board->display.kind == EOS_DISPLAY_JD9165 ? &s_jd9165[eos_display_panel() - 1] : &s_st7701_panel;

    esp_ldo_channel_handle_t ldo;
    const esp_ldo_channel_config_t ldo_config = { .chan_id = PHY_LDO, .voltage_mv = PHY_MILLIVOLTS };
    ESP_RETURN_ON_ERROR(esp_ldo_acquire_channel(&ldo_config, &ldo), TAG, "power");

    esp_lcd_dsi_bus_handle_t bus;
    const esp_lcd_dsi_bus_config_t bus_config = { .bus_id = 0, .num_data_lanes = 2, .lane_bit_rate_mbps = panel->lane_mbps };
    ESP_RETURN_ON_ERROR(esp_lcd_new_dsi_bus(&bus_config, &bus), TAG, "bus");
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_dbi_io_config_t io_config = { .virtual_channel = 0, .lcd_cmd_bits = 8, .lcd_param_bits = 8 };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_dbi(bus, &io_config, &io), TAG, "commands");
    esp_lcd_panel_handle_t video;
    const esp_lcd_dpi_panel_config_t video_config = {
        .virtual_channel = 0,
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = panel->pixel_mhz,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565,
        .num_fbs = 1,
        .video_timing = panel->timing,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_dpi(bus, &video_config, &video), TAG, "video");
    ESP_RETURN_ON_ERROR(esp_lcd_dpi_panel_get_frame_buffer(video, 1, (void **)&s_frame), TAG, "frame");
    const size_t frame_size = (size_t)panel->timing.h_size * panel->timing.v_size * sizeof(*s_frame);
    memset(s_frame, 0, frame_size);
    esp_cache_msync(s_frame, frame_size, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);

    /* The commands go out between the lines of the image: it has to run first, or they can stay in the chip */
    reset(board->display.reset, panel->other_reset);
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(video), TAG, "start");
    ESP_RETURN_ON_ERROR(send_steps(io, panel->steps, panel->count), TAG, "panel");
    ESP_RETURN_ON_ERROR(send_steps(io, last, sizeof(last) / sizeof(last[0])), TAG, "panel");

    s_width = panel->timing.h_size;
    s_height = panel->timing.v_size;
    eos_panel_frame = draw_frame;
    eos_panel_frame_wait = wait_frame;
    eos_panel_write = write_pixels;
    eos_panel_wait = no_wait;
    eos_panel_swapped = false;
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(display, flush);
    return ESP_OK;
}
#else
esp_err_t eos_panel_dsi_init(lv_display_t *display) { return ESP_ERR_NOT_SUPPORTED; }
#endif
