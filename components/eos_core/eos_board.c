#include "eos_board.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_common.h"
#include "esp_log.h"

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
    .touch = true,
    .battery = { EOS_BATTERY_ADC, .adc_pin = 4, .upper = 1050, .lower = 2150 },
    .speaker = -1,
};
#elif CONFIG_EOS_BOARD_QEMU
#if CONFIG_EOS_QEMU_TOUCH
#define QEMU_TOUCH true
#else
#define QEMU_TOUCH false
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

static void deselect(int pin)
{
    if (pin < 0) return;
    gpio_set_level(pin, 1);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
}

void eos_board_silence_speaker(void)
{
    if (s_board.speaker < 0) return;
    gpio_set_level(s_board.speaker, 0);
    gpio_set_direction(s_board.speaker, GPIO_MODE_OUTPUT);
}

esp_err_t eos_board_spi_start(void)
{
    static bool started;
    if (started) return ESP_OK;
    if (s_board.spi_mosi < 0) return ESP_ERR_NOT_SUPPORTED;
    deselect(s_board.sd_cs);
    deselect(s_board.display.cs);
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
