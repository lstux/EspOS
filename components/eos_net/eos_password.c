#include "eos.h"
#include "eos_wifi.h"

#include <string.h>
#include "esp_random.h"
#include "nvs.h"

#define KEY "password"

esp_err_t eos_password_set(const char *password)
{
    size_t len = strlen(password);
    if (len < 8 || len > 63) return ESP_ERR_INVALID_SIZE;
    for (size_t i = 0; i < len; i++) {
        if (password[i] < 0x20 || password[i] > 0x7e) return ESP_ERR_INVALID_ARG;
    }
    return eos_config_set(KEY, password);
}

esp_err_t eos_password_get(char *out, size_t size)
{
    esp_err_t err = eos_config_get(KEY, out, size);
    if (err != ESP_ERR_NVS_NOT_FOUND) return err;

    /* Without look-alikes such as 0/o and 1/l, as people copy it by hand. 32 characters: no bias. */
    static const char alphabet[] = "abcdefghijkmnpqrstuvwxyz23456789";
    _Static_assert(sizeof(alphabet) - 1 == 32, "the alphabet must divide 256");
    char password[13];
    uint8_t random[sizeof(password) - 1];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0; i < sizeof(random); i++) password[i] = alphabet[random[i] % 32];
    password[sizeof(password) - 1] = '\0';
    err = eos_password_set(password);
    if (err == ESP_OK && strlcpy(out, password, size) >= size) err = ESP_ERR_INVALID_SIZE;
    return err;
}
