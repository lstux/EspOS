/* The pins, the name on the network and the clock */
#include "eos_web_priv.h"
#include "eos_gpio.h"
#include "eos_net.h"

#include <string.h>
#include <time.h>

static const char *const s_modes[] = { "busy", "free", "in", "in_up", "in_down", "out", "pwm" };
#define MODE_COUNT (sizeof(s_modes) / sizeof(s_modes[0]))

esp_err_t eos_web_get_gpio(httpd_req_t *req)
{
    cJSON *json = cJSON_CreateArray();
    for (int pin = 0; pin < eos_gpio_count(); pin++) {
        eos_gpio_info_t info;
        if (eos_gpio_get(pin, &info) != ESP_OK || info.mode == EOS_GPIO_BUSY) continue;
        cJSON *item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "pin", pin);
        cJSON_AddStringToObject(item, "mode", s_modes[info.mode]);
        cJSON_AddBoolToObject(item, "input_only", info.input_only);
        if (info.mode == EOS_GPIO_PWM) {
            cJSON_AddNumberToObject(item, "duty", info.duty);
            cJSON_AddNumberToObject(item, "frequency", info.frequency);
        } else if (info.mode != EOS_GPIO_FREE) {
            cJSON_AddNumberToObject(item, "level", info.level);
        }
        cJSON_AddItemToArray(json, item);
    }
    return eos_web_send_json(req, json);
}

/* @return @a fallback when there is no such number */
static double number(const cJSON *json, const char *name, double fallback)
{
    const cJSON *item = cJSON_GetObjectItem(json, name);
    return cJSON_IsNumber(item) ? item->valuedouble : fallback;
}

esp_err_t eos_web_post_gpio(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    const int pin = number(json, "pin", -1);
    const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(json, "mode"));
    size_t mode = 0;
    while (name && mode < MODE_COUNT && strcmp(name, s_modes[mode]) != 0) mode++;
    const double frequency = number(json, "frequency", EOS_GPIO_FREQ_DEFAULT);
    if (!name || mode == EOS_GPIO_BUSY || mode == MODE_COUNT || frequency < 0 || frequency > EOS_GPIO_FREQ_MAX) err = ESP_ERR_INVALID_ARG;
    else if (mode == EOS_GPIO_FREE) err = eos_gpio_release(pin);
    else if (mode == EOS_GPIO_OUTPUT) err = eos_gpio_write(pin, number(json, "level", 0) != 0);
    else if (mode == EOS_GPIO_PWM) err = eos_gpio_pwm(pin, number(json, "duty", 0), frequency);
    else err = eos_gpio_input(pin, mode);
    cJSON_Delete(json);

    if (err == ESP_OK) return eos_web_get_gpio(req);
    if (err == ESP_ERR_NO_MEM) return eos_web_send_error(req, "409 Conflict", "pwm");
    if (err == ESP_ERR_INVALID_ARG) return eos_web_send_error(req, "400 Bad Request", "values");
    return eos_web_send_error(req, "400 Bad Request", "pin");
}

esp_err_t eos_web_get_settings(httpd_req_t *req)
{
    eos_net_settings_t s;
    eos_net_get(&s);
    char text[24];
    struct tm local;
    const time_t now = time(NULL);
    localtime_r(&now, &local);
    strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "hostname", s.hostname);
    cJSON_AddStringToObject(json, "ntp", s.ntp_server);
    cJSON_AddStringToObject(json, "timezone", s.timezone);
    cJSON_AddBoolToObject(json, "synced", s.time_synced);
    cJSON_AddStringToObject(json, "time", local.tm_year > 120 ? text : "");     /* it starts in 1970 */
    return eos_web_send_json(req, json);
}

esp_err_t eos_web_post_settings(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    const char *hostname = cJSON_GetStringValue(cJSON_GetObjectItem(json, "hostname"));
    const char *ntp = cJSON_GetStringValue(cJSON_GetObjectItem(json, "ntp"));
    const char *timezone = cJSON_GetStringValue(cJSON_GetObjectItem(json, "timezone"));
    const char *wrong = "hostname";
    err = hostname ? eos_net_set_hostname(hostname) : ESP_OK;
    if (err == ESP_OK && ntp) {
        wrong = "ntp";
        err = eos_net_set_ntp_server(ntp);
    }
    if (err == ESP_OK && timezone) {
        wrong = "timezone";
        err = eos_net_set_timezone(timezone);
    }
    cJSON_Delete(json);
    if (err == ESP_ERR_INVALID_ARG) return eos_web_send_error(req, "400 Bad Request", wrong);
    if (err != ESP_OK) return eos_web_send_error(req, "500 Internal Server Error", esp_err_to_name(err));
    return eos_web_get_settings(req);
}
