#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_types.h"
#include "esp_err.h"

typedef enum { EOS_SD_NONE, EOS_SD_SPI, EOS_SD_SDMMC } eos_sd_kind_t;
typedef enum { EOS_DISPLAY_NONE, EOS_DISPLAY_ILI9342, EOS_DISPLAY_ST7796, EOS_DISPLAY_ST7789, EOS_DISPLAY_QEMU, EOS_DISPLAY_JD9165, EOS_DISPLAY_ST7701 } eos_display_kind_t;

typedef enum { EOS_TOUCH_NONE, EOS_TOUCH_CST826, EOS_TOUCH_XPT2046, EOS_TOUCH_QEMU, EOS_TOUCH_GT911 } eos_touch_kind_t;

typedef enum { EOS_BATTERY_NONE, EOS_BATTERY_ADC, EOS_BATTERY_IP5306, EOS_BATTERY_QEMU } eos_battery_kind_t;

/** What the services need to know about a board. A new board is one more entry in eos_board.c. */
typedef struct {
    const char *name;
    /** Held high from the start: they keep the board and its peripherals powered. 0 for none. */
    int power[2];
    /** The SPI bus that the SD card and the display share */
    int spi_host, spi_mosi, spi_miso, spi_sclk;
    eos_sd_kind_t sd;
    int sd_cs;
    int sd_clk, sd_cmd, sd_d0;      /* EOS_SD_SDMMC, when the chip lets the board choose them */
    /** Regulator of the ESP32-P4 that powers the card. The card is then on slot 0, with 4 data lines, whose pins the chip imposes. 0 for none. */
    int sd_ldo;
    struct {
        eos_display_kind_t kind;
        int width, height;          /* in landscape. What draws uses eos_screen_width() and eos_screen_height(). */
        int cs, dc, reset, backlight;
        bool parallel;              /* on 8 data lines instead of the SPI bus */
        int wr, data[8];            /* only then */
        bool portrait;              /* MIPI DSI panels: its lines are the columns of the landscape image */
    } display;
    /** Front buttons, left to right, pressed when low. -1 when there are none. A board with one button has the middle one. */
    int buttons[3];
    int i2c_sda, i2c_scl;
    /** The pin that an M5Stack face pulls low when it has data. -1 when the board takes no face. */
    int face_irq;
    /** CST826: capacitive, on the I2C bus. GT911: the same, larger. XPT2046: resistive, on an SPI bus of its own. */
    eos_touch_kind_t touch;
    struct { int sclk, miso, mosi, cs, irq; } touch_spi;    /* EOS_TOUCH_XPT2046 */
    int touch_reset, touch_irq;                             /* EOS_TOUCH_GT911, -1 when not connected */
    /** PCF8574 on the I2C bus, with the reset of the display and the charging signal (low while charging) on these outputs */
    struct { bool present; int display_reset, charging; } expander;
    struct {
        eos_battery_kind_t kind;
        int adc_pin;                /* EOS_BATTERY_ADC: behind a divider */
        int upper, lower;           /* its resistors, in the same unit */
    } battery;
    /** Input of the speaker amplifier. Held low from the start, because left floating it picks up the radio and hisses. -1 when there is none. */
    int speaker;
    /** An ES8311 codec on the I2C bus (address 0x18) and the I2S port to it. The amplifier is the @a speaker pin, held high while playing. */
    struct { bool codec; int mclk, bclk, ws, dout; } audio;
    /** Pins taken by something that has no field above, one bit each: not for `gpio` */
    uint64_t other_pins;
} eos_board_t;

const eos_board_t *eos_board(void);

/* ---- Orientation of the display: landscape, or portrait if the user chose it ---- */

/** True on a touch screen. The buttons of the other boards are below the landscape image. */
bool eos_screen_can_turn(void);
/** True when the display is in portrait: a quarter turn, with the left side of the landscape image at the top */
bool eos_screen_portrait(void);
int eos_screen_width(void);
int eos_screen_height(void);
/** Saves the orientation for the next start. @return ESP_ERR_NOT_SUPPORTED on a display that stays in landscape */
esp_err_t eos_screen_save_portrait(bool portrait);
/** Reads the saved orientation. Called once by eos_init(), as nothing can turn while the board runs. */
void eos_screen_load(void);

/** Starts the SPI bus on first use. Keeps the chip selects of the SD card and the display inactive until their drivers take over. */
esp_err_t eos_board_spi_start(void);
/** Starts the I2C bus on first use. */
esp_err_t eos_board_i2c(i2c_master_bus_handle_t *out);
/** Sets an output of the expander. The others stay as they are, high at first. */
esp_err_t eos_board_expander_set(int output, bool high);
/** Reads an output that was left high, which something on the board can pull low. */
esp_err_t eos_board_expander_get(int output, bool *high);
/** Call before anything else. Powers the board, and holds the speaker input low. */
void eos_board_prepare(void);
/** True when the board can switch itself off */
bool eos_board_has_power_off(void);
/** Switches the board off. On USB, which keeps it powered, it sleeps until its middle button is pressed. */
void eos_board_power_off(void);
