#pragma once
#include <stdbool.h>
#include "driver/i2c_types.h"
#include "esp_err.h"

typedef enum { EOS_SD_NONE, EOS_SD_SPI, EOS_SD_SDMMC } eos_sd_kind_t;
typedef enum { EOS_DISPLAY_NONE, EOS_DISPLAY_ILI9342, EOS_DISPLAY_ST7796, EOS_DISPLAY_ST7789, EOS_DISPLAY_QEMU } eos_display_kind_t;

typedef enum { EOS_BATTERY_NONE, EOS_BATTERY_ADC, EOS_BATTERY_IP5306, EOS_BATTERY_QEMU } eos_battery_kind_t;

/** What the services need to know about a board. A new board is one more entry in eos_board.c. */
typedef struct {
    const char *name;
    /** The SPI bus that the SD card and the display share */
    int spi_host, spi_mosi, spi_miso, spi_sclk;
    eos_sd_kind_t sd;
    int sd_cs;
    int sd_clk, sd_cmd, sd_d0;      /* EOS_SD_SDMMC, when the chip lets the board choose them */
    struct {
        eos_display_kind_t kind;
        int width, height;
        int cs, dc, reset, backlight;
    } display;
    /** Front buttons, left to right, pressed when low. -1 when there are none. A board with one button has the middle one. */
    int buttons[3];
    int i2c_sda, i2c_scl;
    /** The pin that an M5Stack face pulls low when it has data. -1 when the board takes no face. */
    int face_irq;
    /** CST826 touch panel on the I2C bus */
    bool touch;
    /** PCF8574 on the I2C bus, with the reset of the display and the charging signal (low while charging) on these outputs */
    struct { bool present; int display_reset, charging; } expander;
    struct {
        eos_battery_kind_t kind;
        int adc_pin;                /* EOS_BATTERY_ADC: behind a divider */
        int upper, lower;           /* its resistors, in the same unit */
    } battery;
    /** Input of the speaker amplifier. Held low from the start, because left floating it picks up the radio and hisses. -1 when there is none. */
    int speaker;
} eos_board_t;

const eos_board_t *eos_board(void);
/** Starts the SPI bus on first use. Keeps the chip selects of the SD card and the display inactive until their drivers take over. */
esp_err_t eos_board_spi_start(void);
/** Starts the I2C bus on first use. */
esp_err_t eos_board_i2c(i2c_master_bus_handle_t *out);
/** Sets an output of the expander. The others stay as they are, high at first. */
esp_err_t eos_board_expander_set(int output, bool high);
/** Reads an output that was left high, which something on the board can pull low. */
esp_err_t eos_board_expander_get(int output, bool *high);
/** Holds the speaker input low. A pin handed over with the gpio command is released as usual. */
void eos_board_silence_speaker(void);
