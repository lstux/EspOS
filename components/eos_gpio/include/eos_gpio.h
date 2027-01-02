/* The pins that the board leaves free. Nothing is saved: a restart frees them all. */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    EOS_GPIO_BUSY,              /* used by the board: display, flash, console... */
    EOS_GPIO_FREE,
    EOS_GPIO_INPUT,
    EOS_GPIO_INPUT_PULL_UP,
    EOS_GPIO_INPUT_PULL_DOWN,
    EOS_GPIO_OUTPUT,
    EOS_GPIO_PWM,
} eos_gpio_mode_t;

typedef struct {
    eos_gpio_mode_t mode;
    bool input_only;            /* such a pin has no pull resistor either */
    int level;                  /* inputs and outputs */
    float duty;                 /* PWM: 0 to 100 % */
    uint32_t frequency;         /* PWM: Hz */
} eos_gpio_info_t;

#define EOS_GPIO_FREQ_MIN 10
#define EOS_GPIO_FREQ_MAX 40000
#define EOS_GPIO_FREQ_DEFAULT 1000

/*
 * The functions below return:
 *   ESP_ERR_NOT_FOUND       the chip has no such pin
 *   ESP_ERR_INVALID_STATE   the board uses it
 *   ESP_ERR_NOT_SUPPORTED   it is input only
 *   ESP_ERR_INVALID_ARG     bad mode, duty or frequency
 *   ESP_ERR_NO_MEM          too many PWM pins (7), or different frequencies (3)
 */

typedef enum {
    EOS_HEADER_GPIO, EOS_HEADER_3V3, EOS_HEADER_5V, EOS_HEADER_GND, EOS_HEADER_NC,
    EOS_HEADER_RADIO,           /* a pin of another chip: not driven from here */
} eos_header_kind_t;

typedef struct {
    eos_header_kind_t kind;
    int8_t gpio;                /* -1 unless EOS_HEADER_GPIO */
    const char *label;
} eos_header_pin_t;

/** The board's expansion connector, two pins per row, in the order of their numbers. NULL when it isn't described. */
const eos_header_pin_t *eos_gpio_header(int *count, const char **name);

/** Every pin number is below this one. */
int eos_gpio_count(void);
/** Only fails with ESP_ERR_NOT_FOUND. */
esp_err_t eos_gpio_get(int pin, eos_gpio_info_t *out);
/** @param mode one of the EOS_GPIO_INPUT modes */
esp_err_t eos_gpio_input(int pin, eos_gpio_mode_t mode);
esp_err_t eos_gpio_write(int pin, int level);
esp_err_t eos_gpio_pwm(int pin, float duty, uint32_t frequency);
esp_err_t eos_gpio_release(int pin);

#ifdef __cplusplus
}
#endif
