#include "eos.h"
#include "eos_app_symbols.h"
#include "eos_gpio.h"
#include "eos_input.h"
#include "eos_wifi.h"

#include "esp_elf.h"
#include "private/elf_symbol.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* What an ELF app can call, besides elf_loader's own libc and ESP-IDF tables */
static const struct esp_elfsym s_symbols[] = {
    ESP_ELFSYM_EXPORT(eos_version),
    ESP_ELFSYM_EXPORT(eos_abi_supported),
    ESP_ELFSYM_EXPORT(eos_info),
    ESP_ELFSYM_EXPORT(eos_config_get),
    ESP_ELFSYM_EXPORT(eos_config_set),
    ESP_ELFSYM_EXPORT(eos_config_erase),
    ESP_ELFSYM_EXPORT(eos_fs_mounts),
    ESP_ELFSYM_EXPORT(eos_fs_usage),
    ESP_ELFSYM_EXPORT(eos_path_resolve),
    ESP_ELFSYM_EXPORT(eos_path_cwd),
    ESP_ELFSYM_EXPORT(eos_key_read),
    ESP_ELFSYM_EXPORT(eos_key_grab),
    ESP_ELFSYM_EXPORT(eos_key_name),
    ESP_ELFSYM_EXPORT(eos_gamepad_state),
    ESP_ELFSYM_EXPORT(eos_gpio_count),
    ESP_ELFSYM_EXPORT(eos_gpio_get),
    ESP_ELFSYM_EXPORT(eos_gpio_input),
    ESP_ELFSYM_EXPORT(eos_gpio_write),
    ESP_ELFSYM_EXPORT(eos_gpio_pwm),
    ESP_ELFSYM_EXPORT(eos_gpio_release),
    ESP_ELFSYM_EXPORT(eos_wifi_start),
    ESP_ELFSYM_EXPORT(eos_wifi_status),
    ESP_ELFSYM_EXPORT(esp_timer_get_time),
    ESP_ELFSYM_EXPORT(esp_err_to_name),
    ESP_ELFSYM_EXPORT(vTaskDelay),
    ESP_ELFSYM_END
};

int eos_app_symbols_register(void) { return esp_elf_register_symbol(s_symbols); }
