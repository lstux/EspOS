#include "eos_gpio.h"
#include "eos_board.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_private/esp_gpio_reserve.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"
#include "soc/soc_caps.h"
#include "soc/uart_pins.h"

/* Channel 0 and timer 0 belong to the backlight, see eos_display.c */
#define FIRST_CHANNEL 1
#define FIRST_TIMER 1
#define CHANNEL_COUNT SOC_LEDC_CHANNEL_NUM
#define TIMER_COUNT SOC_LEDC_TIMER_NUM
/* 80 MHz on all chips */
#if CONFIG_IDF_TARGET_ESP32P4
#define PWM_CLOCK LEDC_USE_PLL_DIV_CLK
#else
#define PWM_CLOCK LEDC_USE_APB_CLK
#endif
/* Enough for a servo, and reachable from EOS_GPIO_FREQ_MIN with the 80 MHz clock */
#define MAX_RESOLUTION 13

typedef struct {
    uint8_t mode;               /* 0 when EspOS didn't set the pin up */
    uint8_t level;
    uint8_t channel;
    float duty;
} pin_t;

static pin_t s_pins[SOC_GPIO_PIN_COUNT];
static struct { uint32_t frequency; uint8_t users; uint8_t resolution; } s_timers[TIMER_COUNT];
static uint8_t s_channel_timer[CHANNEL_COUNT];      /* 0 when the channel is free */

static SemaphoreHandle_t lock(void)
{
    static StaticSemaphore_t buffer;
    static SemaphoreHandle_t mutex;
    static portMUX_TYPE spin = portMUX_INITIALIZER_UNLOCKED;
    portENTER_CRITICAL(&spin);
    if (!mutex) mutex = xSemaphoreCreateMutexStatic(&buffer);
    portEXIT_CRITICAL(&spin);
    xSemaphoreTake(mutex, portMAX_DELAY);
    return mutex;
}

int eos_gpio_count(void) { return SOC_GPIO_PIN_COUNT; }

static bool board_uses(int pin)
{
    const eos_board_t *b = eos_board();
    const int pins[] = {
        b->spi_mosi, b->spi_miso, b->spi_sclk, b->sd_cs,
        b->display.cs, b->display.dc, b->display.reset, b->display.backlight,
        b->buttons[0], b->buttons[1], b->buttons[2], b->i2c_sda, b->i2c_scl, b->face_irq,
        b->power[0] ? b->power[0] : -1, b->power[1] ? b->power[1] : -1,
        b->sd_clk, b->sd_cmd, b->sd_d0, b->battery.kind == EOS_BATTERY_ADC ? b->battery.adc_pin : -1,
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG && CONFIG_IDF_TARGET_ESP32S3
        19, 20,
#elif CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG && CONFIG_IDF_TARGET_ESP32P4
        24, 25,
#elif !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
        U0TXD_GPIO_NUM, U0RXD_GPIO_NUM,
#endif
    };
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        if (pins[i] == pin) return true;
    }
    if (b->other_pins >> pin & 1) return true;
    if (b->touch == EOS_TOUCH_GT911 && (pin == b->touch_reset || pin == b->touch_irq)) return true;
    if (b->display.parallel) {
        if (pin == b->display.wr) return true;
        for (int i = 0; i < 8; i++) {
            if (pin == b->display.data[i]) return true;
        }
    }
    if (b->touch == EOS_TOUCH_XPT2046) {
        if (pin == b->touch_spi.sclk || pin == b->touch_spi.miso || pin == b->touch_spi.mosi || pin == b->touch_spi.cs || pin == b->touch_spi.irq) return true;
    }
#if CONFIG_IDF_TARGET_ESP32
    /* The pins of slot 1, that the chip imposes */
    if (b->sd == EOS_SD_SDMMC && (pin == 2 || pin == 4 || (pin >= 12 && pin <= 15))) return true;
#endif
    return false;
}

/* Call with the lock held */
static esp_err_t check(int pin, bool output)
{
    if (!GPIO_IS_VALID_GPIO(pin)) return ESP_ERR_NOT_FOUND;
    /* ESP-IDF knows the pins of the flash, which depend on the chip, and those of its drivers */
    if (!s_pins[pin].mode && (board_uses(pin) || esp_gpio_is_reserved(BIT64(pin)))) return ESP_ERR_INVALID_STATE;
    if (output && !GPIO_IS_VALID_OUTPUT_GPIO(pin)) return ESP_ERR_NOT_SUPPORTED;
    return ESP_OK;
}

/* Call with the lock held */
static void stop_pwm(int pin)
{
    if (s_pins[pin].mode != EOS_GPIO_PWM) return;
    const int channel = s_pins[pin].channel;
    ledc_stop(LEDC_LOW_SPEED_MODE, channel, 0);
    s_timers[s_channel_timer[channel]].users--;
    s_channel_timer[channel] = 0;
}

/* Call with the lock held. Leaves the pin floating, disconnected and unknown to EspOS. */
static void release(int pin)
{
    stop_pwm(pin);
    gpio_reset_pin(pin);
    gpio_pullup_dis(pin);       /* gpio_reset_pin() turns it on */
    esp_gpio_revoke(BIT64(pin));
    memset(&s_pins[pin], 0, sizeof(s_pins[pin]));
}

esp_err_t eos_gpio_get(int pin, eos_gpio_info_t *out)
{
    memset(out, 0, sizeof(*out));
    SemaphoreHandle_t mutex = lock();
    esp_err_t err = check(pin, false);
    if (err == ESP_OK) {
        const pin_t *p = &s_pins[pin];
        out->mode = p->mode ? p->mode : EOS_GPIO_FREE;
        out->input_only = !GPIO_IS_VALID_OUTPUT_GPIO(pin);
        if (p->mode == EOS_GPIO_OUTPUT) {
            out->level = p->level;
        } else if (p->mode == EOS_GPIO_PWM) {
            out->duty = p->duty;
            out->frequency = s_timers[s_channel_timer[p->channel]].frequency;
        } else if (p->mode) {
            out->level = gpio_get_level(pin);
        }
    } else if (err == ESP_ERR_INVALID_STATE) {
        out->mode = EOS_GPIO_BUSY;
        err = ESP_OK;
    }
    xSemaphoreGive(mutex);
    return err;
}

esp_err_t eos_gpio_input(int pin, eos_gpio_mode_t mode)
{
    if (mode < EOS_GPIO_INPUT || mode > EOS_GPIO_INPUT_PULL_DOWN) return ESP_ERR_INVALID_ARG;
    SemaphoreHandle_t mutex = lock();
    esp_err_t err = check(pin, mode != EOS_GPIO_INPUT);
    if (err == ESP_OK) {
        release(pin);
        const gpio_config_t config = {
            .pin_bit_mask = BIT64(pin),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = mode == EOS_GPIO_INPUT_PULL_UP,
            .pull_down_en = mode == EOS_GPIO_INPUT_PULL_DOWN,
        };
        err = gpio_config(&config);
        if (err == ESP_OK) s_pins[pin].mode = mode;
    }
    xSemaphoreGive(mutex);
    return err;
}

esp_err_t eos_gpio_write(int pin, int level)
{
    SemaphoreHandle_t mutex = lock();
    esp_err_t err = check(pin, true);
    if (err == ESP_OK && s_pins[pin].mode != EOS_GPIO_OUTPUT) {
        release(pin);
        /* The level comes first, so that the pin doesn't start with the other one */
        gpio_set_level(pin, level != 0);
        err = gpio_set_direction(pin, GPIO_MODE_OUTPUT);
        if (err == ESP_OK) s_pins[pin].mode = EOS_GPIO_OUTPUT;
    }
    if (err == ESP_OK) {
        err = gpio_set_level(pin, level != 0);
        s_pins[pin].level = level != 0;
    }
    xSemaphoreGive(mutex);
    return err;
}

/* Call with the lock held. The pins with the same frequency share a timer. @return 0 when none is free */
static int take_timer(uint32_t frequency)
{
    int timer = 0;
    for (int i = FIRST_TIMER; i < TIMER_COUNT; i++) {
        if (s_timers[i].users && s_timers[i].frequency == frequency) return i;
        if (!s_timers[i].users && !timer) timer = i;
    }
    if (!timer) return 0;
    const uint32_t found = ledc_find_suitable_duty_resolution(80000000, frequency);
    const uint8_t resolution = found < MAX_RESOLUTION ? found : MAX_RESOLUTION;
    const ledc_timer_config_t config = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = resolution, .timer_num = timer,
        .freq_hz = frequency, .clk_cfg = PWM_CLOCK,
    };
    if (ledc_timer_config(&config) != ESP_OK) return 0;
    s_timers[timer].frequency = frequency;
    s_timers[timer].resolution = resolution;
    return timer;
}

/* Call with the lock held */
static esp_err_t start_pwm(int pin, uint32_t frequency)
{
    int channel = FIRST_CHANNEL;
    while (channel < CHANNEL_COUNT && s_channel_timer[channel]) channel++;
    const int timer = channel < CHANNEL_COUNT ? take_timer(frequency) : 0;
    if (!timer) return ESP_ERR_NO_MEM;
    const ledc_channel_config_t config = {
        .gpio_num = pin, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = channel, .timer_sel = timer, .duty = 0,
    };
    esp_err_t err = ledc_channel_config(&config);
    if (err != ESP_OK) return err;
    s_channel_timer[channel] = timer;
    s_timers[timer].users++;
    s_pins[pin].mode = EOS_GPIO_PWM;
    s_pins[pin].channel = channel;
    return ESP_OK;
}

esp_err_t eos_gpio_pwm(int pin, float duty, uint32_t frequency)
{
    if (!(duty >= 0 && duty <= 100) || frequency < EOS_GPIO_FREQ_MIN || frequency > EOS_GPIO_FREQ_MAX) return ESP_ERR_INVALID_ARG;
    SemaphoreHandle_t mutex = lock();
    esp_err_t err = check(pin, true);
    if (err == ESP_OK && (s_pins[pin].mode != EOS_GPIO_PWM || s_timers[s_channel_timer[s_pins[pin].channel]].frequency != frequency)) {
        release(pin);
        err = start_pwm(pin, frequency);
    }
    if (err == ESP_OK) {
        const int channel = s_pins[pin].channel;
        const uint32_t steps = 1u << s_timers[s_channel_timer[channel]].resolution;
        err = ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, (uint32_t)(duty * steps / 100 + 0.5f));
        if (err == ESP_OK) err = ledc_update_duty(LEDC_LOW_SPEED_MODE, channel);
        s_pins[pin].duty = duty;
    }
    xSemaphoreGive(mutex);
    return err;
}

esp_err_t eos_gpio_release(int pin)
{
    SemaphoreHandle_t mutex = lock();
    esp_err_t err = check(pin, false);
    if (err == ESP_OK && s_pins[pin].mode) release(pin);
    xSemaphoreGive(mutex);
    return err;
}
