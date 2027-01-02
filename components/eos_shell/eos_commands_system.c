/* The commands for the pins, the name on the network and the clock */
#include "eos_commands.h"
#include "eos_gpio.h"
#include "eos_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- gpio ---- */

static void print_pin(int pin, const eos_gpio_info_t *info)
{
    static const char *const modes[] = { "used by the board", "free", "input", "input, pull-up", "input, pull-down", "output" };
    printf("%-4d ", pin);
    if (info->mode == EOS_GPIO_PWM) printf("pwm %g %% at %u Hz\n", info->duty, (unsigned)info->frequency);
    else if (info->mode >= EOS_GPIO_INPUT) printf("%s: %s\n", modes[info->mode], info->level ? "high" : "low");
    else printf("%s%s\n", modes[info->mode], info->mode == EOS_GPIO_FREE && info->input_only ? ", input only" : "");
}

static int gpio_list(void)
{
    printf("Pin  State\n");
    for (int pin = 0; pin < eos_gpio_count(); pin++) {
        eos_gpio_info_t info;
        if (eos_gpio_get(pin, &info) == ESP_OK && info.mode != EOS_GPIO_BUSY) print_pin(pin, &info);
    }
    return 0;
}

static bool is_one_of(const char *text, const char *a, const char *b, const char *c)
{
    return strcmp(text, a) == 0 || strcmp(text, b) == 0 || strcmp(text, c) == 0;
}

static bool parse_number(const char *text, float *out)
{
    char *end;
    *out = strtof(text, &end);
    return end != text && *end == '\0';
}

static int gpio_usage(void)
{
    printf("usage: gpio                        the pins you can use\n"
           "       gpio <pin>                  read a pin\n"
           "       gpio <pin> up|down          output, high or low\n"
           "       gpio <pin> in [up|down]     input, with a pull-up or a pull-down\n"
           "       gpio <pin> pwm <duty %%> [frequency in Hz, %d by default]\n"
           "       gpio <pin> off              free the pin\n", EOS_GPIO_FREQ_DEFAULT);
    return 2;
}

static int gpio_header(void)
{
    int count;
    const char *name;
    const eos_header_pin_t *pins = eos_gpio_header(&count, &name);
    if (!pins) {
        printf("gpio: the connector of this board is not described\n");
        return 1;
    }
    printf("%s\n", name);
    for (int i = 0; i + 1 < count; i += 2) printf("%8s %2d | %-2d %s\n", pins[i].label, i + 1, i + 2, pins[i + 1].label);
    return 0;
}

int cmd_gpio(int argc, char **argv)
{
    if (argc == 1) return gpio_list();
    if (argc == 2 && strcmp(argv[1], "header") == 0) return gpio_header();
    char *end;
    const int pin = strtol(argv[1], &end, 10);
    if (*end || end == argv[1]) return gpio_usage();

    esp_err_t err;
    const char *action = argc > 2 ? argv[2] : "";
    float duty, frequency = EOS_GPIO_FREQ_DEFAULT;
    if (argc == 2) err = ESP_OK;
    else if (argc == 3 && is_one_of(action, "up", "high", "1")) err = eos_gpio_write(pin, 1);
    else if (argc == 3 && is_one_of(action, "down", "low", "0")) err = eos_gpio_write(pin, 0);
    else if (argc == 3 && strcmp(action, "in") == 0) err = eos_gpio_input(pin, EOS_GPIO_INPUT);
    else if (argc == 4 && strcmp(action, "in") == 0 && strcmp(argv[3], "up") == 0) err = eos_gpio_input(pin, EOS_GPIO_INPUT_PULL_UP);
    else if (argc == 4 && strcmp(action, "in") == 0 && strcmp(argv[3], "down") == 0) err = eos_gpio_input(pin, EOS_GPIO_INPUT_PULL_DOWN);
    else if (argc == 3 && strcmp(action, "off") == 0) err = eos_gpio_release(pin);
    else if ((argc == 4 || argc == 5) && strcmp(action, "pwm") == 0 && parse_number(argv[3], &duty)
             && (argc == 4 || parse_number(argv[4], &frequency))) {
        err = frequency >= 0 && frequency <= EOS_GPIO_FREQ_MAX ? eos_gpio_pwm(pin, duty, frequency) : ESP_ERR_INVALID_ARG;
    } else return gpio_usage();

    eos_gpio_info_t info;
    if (err == ESP_OK) err = eos_gpio_get(pin, &info);
    if (err == ESP_OK) {
        print_pin(pin, &info);
        return 0;
    }
    printf("gpio: %d: %s\n", pin,
           err == ESP_ERR_NOT_FOUND ? "no such pin"
           : err == ESP_ERR_INVALID_STATE ? "used by the board"
           : err == ESP_ERR_NOT_SUPPORTED ? "this pin is input only, without pull resistors"
           : err == ESP_ERR_NO_MEM ? "too many PWM pins (7 at most) or frequencies (3 at most)"
           : err == ESP_ERR_INVALID_ARG ? "the duty goes from 0 to 100 %, the frequency from 10 to 40000 Hz"
           : esp_err_to_name(err));
    return 1;
}

/* ---- hostname, ntp, timezone ---- */

static int set(const char *command, esp_err_t err, const char *help)
{
    if (err == ESP_OK) return 0;
    if (err == ESP_ERR_INVALID_ARG) printf("usage: %s\n", help);
    else printf("%s: %s\n", command, esp_err_to_name(err));
    return err == ESP_ERR_INVALID_ARG ? 2 : 1;
}

int cmd_hostname(int argc, char **argv)
{
    static const char help[] = "hostname [name: 1 to 32 letters, digits and \"-\"]";
    if (argc > 2) return set("hostname", ESP_ERR_INVALID_ARG, help);
    if (argc == 2) return set("hostname", eos_net_set_hostname(argv[1]), help);
    eos_net_settings_t settings;
    eos_net_get(&settings);
    printf("%s (http://%s.local)\n", settings.hostname, settings.hostname);
    return 0;
}

int cmd_ntp(int argc, char **argv)
{
    static const char help[] = "ntp [server | off]";
    if (argc > 2) return set("ntp", ESP_ERR_INVALID_ARG, help);
    if (argc == 2) return set("ntp", eos_net_set_ntp_server(strcmp(argv[1], "off") == 0 ? "" : argv[1]), help);
    eos_net_settings_t settings;
    eos_net_get(&settings);
    if (!settings.ntp_server[0]) printf("off\n");
    else printf("%s, %s\n", settings.ntp_server, settings.time_synced ? "synchronised" : "no answer yet");
    return 0;
}

int cmd_timezone(int argc, char **argv)
{
    static const char help[] = "timezone [TZ value, such as CET-1CEST,M3.5.0,M10.5.0/3 for Paris, or UTC0]";
    if (argc > 2) return set("timezone", ESP_ERR_INVALID_ARG, help);
    if (argc == 2) return set("timezone", eos_net_set_timezone(argv[1]), help);
    eos_net_settings_t settings;
    eos_net_get(&settings);
    printf("%s\n", settings.timezone);
    return 0;
}
