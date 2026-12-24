#pragma once
#include <stdbool.h>

typedef enum { EOS_SD_NONE, EOS_SD_SPI, EOS_SD_SDMMC } eos_sd_kind_t;

/** What the services need to know about a board. A new board is one more entry in eos_board.c. */
typedef struct {
    const char *name;
    eos_sd_kind_t sd;
    int sd_mosi, sd_miso, sd_sclk, sd_cs;
    /** Chip select of a display on the SD card's bus, or -1. Kept inactive so it ignores SD traffic. */
    int display_cs;
} eos_board_t;

const eos_board_t *eos_board(void);
