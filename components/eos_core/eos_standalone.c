#include "eos_app.h"

#ifndef EOS_APP_ELF

#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/**
 * When the OS started this image, it runs from the "app" partition. Selecting the OS for the next
 * boot first means that a reset, a crash or a power cut all lead back to it.
 */
static bool select_os_for_next_boot(void)
{
    const esp_partition_t *os = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, "os");
    if (!os || os == esp_ota_get_running_partition()) return false;
    esp_err_t err = esp_ota_set_boot_partition(os);
    if (err != ESP_OK) printf("EspOS not found: %s\n", esp_err_to_name(err));
    return err == ESP_OK;
}

void eos_standalone_run(const char *name, eos_app_main_t fn)
{
    const bool has_os = select_os_for_next_boot();
    esp_err_t err = eos_init();
    if (err != ESP_OK) printf("%s: services failed: %s\n", name, esp_err_to_name(err));

    char *argv[] = { (char *)name, NULL };
    int ret = fn(1, argv);
    printf("%s: finished with code %d\n", name, ret);
    fflush(stdout);

    if (has_os) {
        printf("Returning to EspOS\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    }
    /* Flashed on its own: nothing to return to. The app's tasks keep running. */
}

#endif
