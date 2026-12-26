#pragma once
#include <stdbool.h>
#include "esp_err.h"

typedef enum { EOS_SD_NONE, EOS_SD_SPI, EOS_SD_SDMMC } eos_sd_kind_t;
typedef enum { EOS_DISPLAY_NONE, EOS_DISPLAY_ILI9342, EOS_DISPLAY_QEMU } eos_display_kind_t;

/** What the services need to know about a board. A new board is one more entry in eos_board.c. */
typedef struct {
    const char *name;
    /** The SPI bus that the SD card and the display share */
    int spi_host, spi_mosi, spi_miso, spi_sclk;
    eos_sd_kind_t sd;
    int sd_cs;
    struct {
        eos_display_kind_t kind;
        int width, height;
        int cs, dc, reset, backlight;
    } display;
    /** Front buttons, left to right, pressed when low. -1 when there are none. */
    int buttons[3];
    /** I2C bus of the M5Stack faces, and the pin that a face pulls low when it has data. -1 when there is none. */
    int face_sda, face_scl, face_irq;
    /** Input of the speaker amplifier. Held low from the start, because left floating it picks up the radio and hisses. -1 when there is none. */
    int speaker;
} eos_board_t;

const eos_board_t *eos_board(void);
/** Starts the SPI bus on first use. Keeps the chip selects of the SD card and the display inactive until their drivers take over. */
esp_err_t eos_board_spi_start(void);
/** Holds the speaker input low. A pin handed over with the gpio command is released as usual. */
void eos_board_silence_speaker(void);
