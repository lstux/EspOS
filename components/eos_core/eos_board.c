#include "eos_board.h"
#include "sdkconfig.h"

#if CONFIG_EOS_BOARD_M5STACK_CORE
/* https://docs.m5stack.com/en/core/Basic */
static const eos_board_t s_board = {
    .name = "M5Stack Core",
    .sd = EOS_SD_SPI,
    .sd_mosi = 23, .sd_miso = 19, .sd_sclk = 18, .sd_cs = 4,
    .display_cs = 14,
};
#elif CONFIG_EOS_BOARD_QEMU
static const eos_board_t s_board = { .name = "ESP32 emulator", .sd = EOS_SD_SDMMC, .display_cs = -1 };
#else
static const eos_board_t s_board = { .name = "Generic " CONFIG_IDF_TARGET, .sd = EOS_SD_NONE, .display_cs = -1 };
#endif

const eos_board_t *eos_board(void) { return &s_board; }
