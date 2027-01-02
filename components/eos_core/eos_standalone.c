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
    /* With two places for the system (eos_update.h), the one that last worked; else "os" */
    char slot[8];
    if (eos_config_get("os_slot", slot, sizeof(slot)) != ESP_OK || (strcmp(slot, "os") && strcmp(slot, "os2"))) strcpy(slot, "os");
    const esp_partition_t *os = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, slot);
    if (!os || os == esp_ota_get_running_partition()) return false;
    esp_err_t err = esp_ota_set_boot_partition(os);
    if (err != ESP_OK) printf("EspOS not found: %s\n", esp_err_to_name(err));
    return err == ESP_OK;
}

void eos_standalone_run(const char *name, eos_app_main_t fn)
{
    esp_err_t err = eos_init();                          /* the settings say where the system is */
    const bool has_os = select_os_for_next_boot();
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
