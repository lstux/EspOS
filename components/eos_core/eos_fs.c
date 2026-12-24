#include "eos.h"
#include "eos_board.h"
#include "eos_fs.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#define DATA_LABEL "data"

static const char *TAG = "eos_fs";
enum { MOUNT_DATA, MOUNT_SD, MOUNT_COUNT };
static eos_mount_t s_mounts[MOUNT_COUNT] = {
    [MOUNT_DATA] = { "/data", "littlefs", false },
    [MOUNT_SD] = { "/sd", "fat", false },
};
static sdmmc_card_t *s_card;

size_t eos_fs_mounts(const eos_mount_t **out)
{
    *out = s_mounts;
    return MOUNT_COUNT;
}

int eos_fs_find_mount(const char *path)
{
    for (int i = 0; i < MOUNT_COUNT; i++) {
        if (s_mounts[i].mounted && strcmp(path, s_mounts[i].path) == 0) return i;
    }
    return -1;
}

esp_err_t eos_fs_usage(const char *path, uint64_t *total, uint64_t *used)
{
    int i = eos_fs_find_mount(path);
    if (i < 0) return ESP_ERR_NOT_FOUND;
    if (i == MOUNT_DATA) {
        size_t t = 0, u = 0;
        esp_err_t err = esp_littlefs_info(DATA_LABEL, &t, &u);
        *total = t;
        *used = u;
        return err;
    }
    uint64_t free_bytes = 0;
    esp_err_t err = esp_vfs_fat_info(path, total, &free_bytes);
    *used = *total - free_bytes;
    return err;
}

static esp_err_t mount_spi(const eos_board_t *board, const esp_vfs_fat_mount_config_t *config)
{
#if SOC_GPSPI_SUPPORTED
    static bool bus_ready;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    if (!bus_ready) {
        if (board->display_cs >= 0) {
            gpio_set_direction(board->display_cs, GPIO_MODE_OUTPUT);
            gpio_set_level(board->display_cs, 1);
        }
        const spi_bus_config_t bus = {
            .mosi_io_num = board->sd_mosi,
            .miso_io_num = board->sd_miso,
            .sclk_io_num = board->sd_sclk,
            .quadwp_io_num = -1,
            .quadhd_io_num = -1,
            .max_transfer_sz = 4096,
        };
        esp_err_t err = spi_bus_initialize(host.slot, &bus, SDSPI_DEFAULT_DMA);
        if (err != ESP_OK) return err;
        bus_ready = true;
    }
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = board->sd_cs;
    slot.host_id = host.slot;
    return esp_vfs_fat_sdspi_mount(s_mounts[MOUNT_SD].path, &host, &slot, config, &s_card);
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

static esp_err_t mount_sdmmc(const esp_vfs_fat_mount_config_t *config)
{
#if SOC_SDMMC_HOST_SUPPORTED
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    return esp_vfs_fat_sdmmc_mount(s_mounts[MOUNT_SD].path, &host, &slot, config, &s_card);
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t eos_fs_sd_mount(void)
{
    if (s_mounts[MOUNT_SD].mounted) return ESP_OK;
    const eos_board_t *board = eos_board();
    /* Never formats: the card may hold the user's files in a format we can't read */
    const esp_vfs_fat_mount_config_t config = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 0,
    };
    esp_err_t err = ESP_ERR_NOT_SUPPORTED;
    if (board->sd == EOS_SD_SPI) err = mount_spi(board, &config);
    if (board->sd == EOS_SD_SDMMC) err = mount_sdmmc(&config);
    s_mounts[MOUNT_SD].mounted = err == ESP_OK;
    return err;
}

esp_err_t eos_fs_sd_unmount(void)
{
    if (!s_mounts[MOUNT_SD].mounted) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_vfs_fat_sdcard_unmount(s_mounts[MOUNT_SD].path, s_card);
    if (err == ESP_OK) s_mounts[MOUNT_SD].mounted = false;
    return err;
}

esp_err_t eos_fs_init(void)
{
    const esp_vfs_littlefs_conf_t data = {
        .base_path = s_mounts[MOUNT_DATA].path,
        .partition_label = DATA_LABEL,
        .format_if_mount_failed = true,
    };
    esp_err_t err = esp_vfs_littlefs_register(&data);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "cannot mount the internal flash: %s", esp_err_to_name(err));
        return err;
    }
    s_mounts[MOUNT_DATA].mounted = true;

    /* A missing card is normal */
    eos_fs_sd_mount();
    return ESP_OK;
}
