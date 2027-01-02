#include "eos.h"
#include "eos_board.h"
#include "eos_fs.h"

#include <string.h>
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

esp_err_t eos_init(void)
{
    static bool done;
    if (done) return ESP_OK;

    eos_board_prepare();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase();
        if (err == ESP_OK) err = nvs_flash_init();
    }
    if (err != ESP_OK) return err;
    eos_screen_load();

    err = eos_fs_init();
    if (err != ESP_OK) return err;
    done = true;
    return ESP_OK;
}

const char *eos_version(void) { return EOS_VERSION; }

bool eos_abi_supported(int abi) { return abi == EOS_ABI_VERSION; }

void eos_info(eos_info_t *out)
{
    memset(out, 0, sizeof(*out));
    esp_chip_info_t chip;
    esp_chip_info(&chip);

    strlcpy(out->board, eos_board()->name, sizeof(out->board));
    strlcpy(out->chip, CONFIG_IDF_TARGET, sizeof(out->chip));
    out->chip_revision = chip.revision;
    out->cores = chip.cores;
    esp_flash_get_physical_size(NULL, &out->flash_size);
    out->psram_size = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    out->ram_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    out->ram_min_free = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#if CONFIG_ELF_LOADER_LOAD_PSRAM
    const uint32_t app_caps = MALLOC_CAP_SPIRAM;        /* where the loader puts them */
#else
    const uint32_t app_caps = MALLOC_CAP_EXEC;
#endif
    out->exec_free = heap_caps_get_free_size(app_caps);
    out->exec_largest = heap_caps_get_largest_free_block(app_caps);
    out->uptime_s = esp_timer_get_time() / 1000000;
    esp_efuse_mac_get_default(out->mac);
}

const char *eos_language(void)
{
#if CONFIG_EOS_LANGUAGE_FR
    return "fr";
#else
    return "en";
#endif
}
