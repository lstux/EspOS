#include "eos_board.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/spi_common.h"

#if CONFIG_EOS_BOARD_M5STACK_CORE
/* https://docs.m5stack.com/en/core/Basic */
static const eos_board_t s_board = {
    .name = "M5Stack Core",
    .spi_host = SPI3_HOST, .spi_mosi = 23, .spi_miso = 19, .spi_sclk = 18,
    .sd = EOS_SD_SPI, .sd_cs = 4,
    .display = { EOS_DISPLAY_ILI9342, 320, 240, .cs = 14, .dc = 27, .reset = 33, .backlight = 32 },
    .buttons = { 39, 38, 37 },
    .face_sda = 21, .face_scl = 22, .face_irq = 5,
    .speaker = 25,
};
#elif CONFIG_EOS_BOARD_QEMU
static const eos_board_t s_board = {
    .name = "ESP32 emulator",
    .spi_mosi = -1,
    .sd = EOS_SD_SDMMC, .sd_cs = -1,
    .display = { EOS_DISPLAY_QEMU, CONFIG_EOS_QEMU_WIDTH, CONFIG_EOS_QEMU_HEIGHT, .cs = -1, .dc = -1, .reset = -1, .backlight = -1 },
    .buttons = { -1, -1, -1 },
    .face_sda = -1, .face_scl = -1, .face_irq = -1,
    .speaker = -1,
};
#else
static const eos_board_t s_board = {
    .name = "Generic " CONFIG_IDF_TARGET,
    .spi_mosi = -1,
    .sd = EOS_SD_NONE, .sd_cs = -1,
    .display = { EOS_DISPLAY_NONE, 0, 0, .cs = -1, .dc = -1, .reset = -1, .backlight = -1 },
    .buttons = { -1, -1, -1 },
    .face_sda = -1, .face_scl = -1, .face_irq = -1,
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
