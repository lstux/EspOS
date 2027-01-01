#include "eos_board.h"
#include "eos.h"
#include "eos_turn.h"
#include "sdkconfig.h"
#include <string.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/rtc_io.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/soc_caps.h"

#if CONFIG_EOS_BOARD_M5STACK_CORE
/* https://docs.m5stack.com/en/core/Basic */
static const eos_board_t s_board = {
    .name = "M5Stack Core",
    .spi_host = SPI3_HOST, .spi_mosi = 23, .spi_miso = 19, .spi_sclk = 18,
    .sd = EOS_SD_SPI, .sd_cs = 4, .sd_clk = -1, .sd_cmd = -1, .sd_d0 = -1,
    .display = { EOS_DISPLAY_ILI9342, 320, 240, .cs = 14, .dc = 27, .reset = 33, .backlight = 32 },
    .buttons = { 39, 38, 37 },
    .i2c_sda = 21, .i2c_scl = 22, .face_irq = 5,
    .speaker = 25,
    .battery = { EOS_BATTERY_IP5306 },
};
#elif CONFIG_EOS_BOARD_ONX3248G035 || CONFIG_EOS_BOARD_ONX2432G028
/* Open Nextion, by ITEAD. Same board with two displays: https://github.com/OpenNextion/OpenNextion-SKU-ONX3248G035 and -ONX2432G028 */
static const eos_board_t s_board = {
    .spi_host = SPI2_HOST, .spi_mosi = 1, .spi_miso = -1, .spi_sclk = 5,
    .sd = EOS_SD_SDMMC, .sd_cs = -1, .sd_clk = 11, .sd_cmd = 10, .sd_d0 = 9,
#if CONFIG_EOS_BOARD_ONX3248G035
    .name = "Open Nextion ONX3248G035",
    .display = { EOS_DISPLAY_ST7796, 480, 320, .cs = 2, .dc = 3, .reset = -1, .backlight = 6 },
    .expander = { .present = true, .display_reset = 6, .charging = 2 },
#else
    .name = "Open Nextion ONX2432G028",
    .display = { EOS_DISPLAY_ST7789, 320, 240, .cs = 2, .dc = 3, .reset = -1, .backlight = 6 },
    .expander = { .present = true, .display_reset = 6, .charging = 3 },
#endif
    .buttons = { -1, 0, -1 },       /* BOOT */
    .i2c_sda = 8, .i2c_scl = 7, .face_irq = -1,
    .touch = EOS_TOUCH_CST826,
    .battery = { EOS_BATTERY_ADC, .adc_pin = 4, .upper = 1050, .lower = 2150 },
    .speaker = -1,
};
#elif CONFIG_EOS_BOARD_T_HMI
/* LilyGO T-HMI: https://github.com/Xinyuan-LilyGO/T-HMI. Pins as in Slovingo (https://github.com/lstux/Slovingo, esp32/firmware). */
static const eos_board_t s_board = {
    .name = "LilyGO T-HMI",
    .power = { 10, 14 },            /* the peripherals and the SD card, then the board itself */
    .spi_mosi = -1, .spi_miso = -1, .spi_sclk = -1,
    .sd = EOS_SD_SDMMC, .sd_cs = -1, .sd_clk = 12, .sd_cmd = 11, .sd_d0 = 13,
    .display = {
        EOS_DISPLAY_ST7789, 320, 240, .cs = 6, .dc = 7, .reset = -1, .backlight = 38,
        .parallel = true, .wr = 8, .data = { 48, 47, 39, 40, 41, 42, 45, 46 },
    },
    .buttons = { -1, 21, -1 },      /* OK */
    .i2c_sda = -1, .i2c_scl = -1, .face_irq = -1,
    .touch = EOS_TOUCH_XPT2046,
    .touch_spi = { .sclk = 1, .miso = 4, .mosi = 3, .cs = 2, .irq = 9 },
    .battery = { EOS_BATTERY_ADC, .adc_pin = 5, .upper = 1, .lower = 1 },
    .speaker = -1,
};
#elif CONFIG_EOS_BOARD_JC1060P470 || CONFIG_EOS_BOARD_JC4880P443
/*
 * Guition, two boards around the same ESP32-P4 module, with an ESP32-C6 for the radio (its pins are in the settings of
 * esp_hosted). From the documents of the manufacturer (https://github.com/wegi1/ESP32P4-JC1060P470C-I_W_Y), ESPHome's
 * mipi_dsi component, https://github.com/pupmeister/JC1060P470C-I-W-Y and https://github.com/ultramcu/guition-jc4880p4-bsp.
 */
#define PIN(n) (1ULL << (n))
/* Common to both boards: the SD card, the ESP32-C6, and the I2S port of the codec (its data from the codec, for the microphone, differs) */
#define P4_PINS (PIN(40) | PIN(41) | PIN(42) | PIN(14) | PIN(15) | PIN(16) | PIN(17) | PIN(18) | PIN(19) | PIN(54) | PIN(9) | PIN(10) | PIN(12) | PIN(13))
static const eos_board_t s_board = {
    .spi_mosi = -1, .spi_miso = -1, .spi_sclk = -1,
    .sd = EOS_SD_SDMMC, .sd_cs = -1, .sd_clk = 43, .sd_cmd = 44, .sd_d0 = 39, .sd_ldo = 4,
#if CONFIG_EOS_BOARD_JC1060P470
    .name = "Guition JC1060P470C",
    .display = { EOS_DISPLAY_JD9165, 1024, 600, .cs = -1, .dc = -1, .reset = 0, .backlight = 23 },
    .touch_reset = 22, .touch_irq = 21,
    /* A schematic that circulates for this board has the amplifier on GPIO 20: on the board, nothing is there, and
     * nothing was heard until GPIO 11 was driven */
    .speaker = 11,                  /* PA_CTRL of the amplifier */
    .other_pins = P4_PINS | PIN(48) | PIN(11),      /* and the data from the codec, for the microphone, and the amplifier */
#else
    .name = "Guition JC4880P443C",
    .display = { EOS_DISPLAY_ST7701, 800, 480, .cs = -1, .dc = -1, .reset = 5, .backlight = 23, .portrait = true },
    .touch_reset = 3, .touch_irq = -1,
    .speaker = 11,                  /* PA_CTRL of the amplifier */
    .other_pins = P4_PINS | PIN(48) | PIN(11),      /* and the data from the codec, for the microphone, and the amplifier */
#endif
    .buttons = { -1, 35, -1 },      /* BOOT */
    .i2c_sda = 7, .i2c_scl = 8, .face_irq = -1,
    .touch = EOS_TOUCH_GT911,
    .audio = { .codec = true, .mclk = 13, .bclk = 12, .ws = 10, .dout = 9 },    /* ES8311, from the schematics of both boards */
};
#elif CONFIG_EOS_BOARD_QEMU
#if CONFIG_EOS_QEMU_TOUCH
#define QEMU_TOUCH EOS_TOUCH_QEMU
#else
#define QEMU_TOUCH EOS_TOUCH_NONE
#endif
static const eos_board_t s_board = {
    .spi_mosi = -1,
#if CONFIG_IDF_TARGET_ESP32S3
    .name = "ESP32-S3 emulator",
    .sd = EOS_SD_NONE,          /* not simulated */
#else
    .name = "ESP32 emulator",
    .sd = EOS_SD_SDMMC,
#endif
    .sd_cs = -1, .sd_clk = -1, .sd_cmd = -1, .sd_d0 = -1,
    .display = { EOS_DISPLAY_QEMU, CONFIG_EOS_QEMU_WIDTH, CONFIG_EOS_QEMU_HEIGHT, .cs = -1, .dc = -1, .reset = -1, .backlight = -1 },
    .buttons = { -1, -1, -1 },
    .i2c_sda = -1, .i2c_scl = -1, .face_irq = -1,
    .touch = QEMU_TOUCH,      /* so that both ways to use the interface are tested */
    .battery = { EOS_BATTERY_QEMU },
    .speaker = -1,
};
#else
static const eos_board_t s_board = {
    .name = "Generic " CONFIG_IDF_TARGET,
    .spi_mosi = -1,
    .sd = EOS_SD_NONE, .sd_cs = -1, .sd_clk = -1, .sd_cmd = -1, .sd_d0 = -1,
    .display = { EOS_DISPLAY_NONE, 0, 0, .cs = -1, .dc = -1, .reset = -1, .backlight = -1 },
    .buttons = { -1, -1, -1 },
    .i2c_sda = -1, .i2c_scl = -1, .face_irq = -1,
    .speaker = -1,
};
#endif

const eos_board_t *eos_board(void) { return &s_board; }

/* ---- Orientation ---- */

#define ORIENTATION_KEY "orientation"

static bool s_portrait;

bool eos_screen_can_turn(void) { return s_board.display.kind != EOS_DISPLAY_NONE && s_board.touch != EOS_TOUCH_NONE; }
bool eos_screen_portrait(void) { return s_portrait; }
int eos_screen_width(void) { return s_portrait ? s_board.display.height : s_board.display.width; }
int eos_screen_height(void) { return s_portrait ? s_board.display.width : s_board.display.height; }

esp_err_t eos_screen_save_portrait(bool portrait)
{
    if (!eos_screen_can_turn()) return ESP_ERR_NOT_SUPPORTED;
    return eos_config_set(ORIENTATION_KEY, portrait ? "portrait" : "landscape");
}

void eos_screen_load(void)
{
    char text[12];
    s_portrait = eos_screen_can_turn() && eos_config_get(ORIENTATION_KEY, text, sizeof(text)) == ESP_OK && strcmp(text, "portrait") == 0;
}

/* ---- Power ---- */

static void hold(int pin, bool high)
{
    if (pin < 0) return;
    gpio_set_level(pin, high);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

void eos_board_prepare(void)
{
    hold(s_board.speaker, false);
    if (!eos_board_has_power_off()) return;
    for (int i = 0; i < 2; i++) hold(s_board.power[i], true);
    vTaskDelay(pdMS_TO_TICKS(50));      /* for what just got its power */
}

bool eos_board_has_power_off(void) { return s_board.power[0] > 0; }

void eos_board_power_off(void)
{
    if (!eos_board_has_power_off()) return;
    for (int i = 0; i < 2; i++) hold(s_board.power[i], false);
    vTaskDelay(pdMS_TO_TICKS(200));
    /* Still here: the power comes from USB */
#if SOC_PM_SUPPORT_EXT0_WAKEUP
    rtc_gpio_pullup_en(s_board.buttons[1]);
    esp_sleep_enable_ext0_wakeup(s_board.buttons[1], 0);
#endif
    esp_deep_sleep_start();
}

esp_err_t eos_board_spi_start(void)
{
    static bool started;
    if (started) return ESP_OK;
    if (s_board.spi_mosi < 0) return ESP_ERR_NOT_SUPPORTED;
    hold(s_board.sd_cs, true);
    hold(s_board.display.cs, true);
    const spi_bus_config_t bus = {
        .mosi_io_num = s_board.spi_mosi,
        .miso_io_num = s_board.spi_miso,
        .sclk_io_num = s_board.spi_sclk,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        /* Room for 24 lines of 16-bit pixels, see eos_display.c */
        .max_transfer_sz = s_board.display.width > 0 ? s_board.display.width * 24 * 2 : 4096,
    };
    esp_err_t err = spi_bus_initialize(s_board.spi_host, &bus, SPI_DMA_CH_AUTO);
    started = err == ESP_OK;
    return err;
}

/* ---- I2C ---- */

#define EXPANDER_ADDRESS 0x38
#define TIMEOUT_MS 20

esp_err_t eos_board_i2c(i2c_master_bus_handle_t *out)
{
    static i2c_master_bus_handle_t bus;
    if (!bus) {
        if (s_board.i2c_sda < 0) return ESP_ERR_NOT_SUPPORTED;
        /* Each probe for something that is not there would log an error */
        esp_log_level_set("i2c.master", ESP_LOG_NONE);
        const i2c_master_bus_config_t config = {
            .i2c_port = -1,
            .sda_io_num = s_board.i2c_sda,
            .scl_io_num = s_board.i2c_scl,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        esp_err_t err = i2c_new_master_bus(&config, &bus);
        if (err != ESP_OK) return err;
    }
    *out = bus;
    return ESP_OK;
}

static esp_err_t expander(i2c_master_dev_handle_t *out)
{
    static i2c_master_dev_handle_t device;
    if (!device) {
        if (!s_board.expander.present) return ESP_ERR_NOT_SUPPORTED;
        i2c_master_bus_handle_t bus;
        esp_err_t err = eos_board_i2c(&bus);
        if (err != ESP_OK) return err;
        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = EXPANDER_ADDRESS, .scl_speed_hz = 100000,
        };
        err = i2c_master_bus_add_device(bus, &config, &device);
        if (err != ESP_OK) return err;
    }
    *out = device;
    return ESP_OK;
}

esp_err_t eos_board_expander_set(int output, bool high)
{
    static uint8_t state = 0xFF;    /* the chip only takes the eight outputs at once */
    i2c_master_dev_handle_t device;
    esp_err_t err = expander(&device);
    if (err != ESP_OK) return err;
    state = high ? state | 1 << output : state & ~(1 << output);
    return i2c_master_transmit(device, &state, 1, TIMEOUT_MS);
}

esp_err_t eos_board_expander_get(int output, bool *high)
{
    i2c_master_dev_handle_t device;
    uint8_t levels;
    esp_err_t err = expander(&device);
    if (err == ESP_OK) err = i2c_master_receive(device, &levels, 1, TIMEOUT_MS);
    if (err == ESP_OK) *high = levels >> output & 1;
    return err;
}

/* ---- Position of the image, see eos_turn.h ---- */

#define KEY_FLIPPED "flipped"
static eos_turn_t s_turn;

/* In portrait on a landscape panel, the quarter turn goes the other way: that is the same as upside down */
static bool turned_over(bool flipped) { return flipped != (s_portrait && !s_board.display.portrait); }

const eos_turn_t *eos_turn_board(void)
{
    if (!s_turn.width) {
        char text[4];
        s_turn.quarter = s_board.display.portrait != s_portrait;
        s_turn.flipped = turned_over(eos_config_get(KEY_FLIPPED, text, sizeof(text)) == ESP_OK && text[0] == '1');
        s_turn.height = eos_screen_height();
        s_turn.width = eos_screen_width();
    }
    return &s_turn;
}

bool eos_turn_flipped(void) { return turned_over(eos_turn_board()->flipped); }

esp_err_t eos_turn_set_flipped(bool flipped)
{
    eos_turn_board();
    s_turn.flipped = turned_over(flipped);
    return eos_config_set(KEY_FLIPPED, flipped ? "1" : "0");
}
