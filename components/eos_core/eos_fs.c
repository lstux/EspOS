#include "eos.h"
#include "eos_board.h"
#include "eos_fs.h"

#include <string.h>
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "soc/soc_caps.h"
#if SOC_SDMMC_IO_POWER_EXTERNAL
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#endif
#include "sdmmc_cmd.h"
#include "freertos/task.h"
#include "freertos/FreeRTOS.h"

#define DATA_LABEL "data"

static const char *TAG = "eos_fs";
enum { MOUNT_DATA, MOUNT_SD, MOUNT_COUNT };
static eos_mount_t s_mounts[MOUNT_COUNT] = {
    [MOUNT_DATA] = { "/data", "littlefs", false },
    [MOUNT_SD] = { "/sd", "fat", false },
};
static sdmmc_card_t *s_card;

/*
 * A writing was seen to fail now and then with a CRC error (0x109) on the JC1060P470, and to pass when done again:
 * the cause is not known. The link (--wrap, CMakeLists.txt) puts this in front of the function of ESP-IDF.
 */
esp_err_t __real_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start_block, size_t block_count);

esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start_block, size_t block_count)
{
    esp_err_t err = __real_sdmmc_write_sectors(card, src, start_block, block_count);
    for (int turn = 2; turn <= 3 && (err == ESP_ERR_INVALID_CRC || err == ESP_ERR_TIMEOUT); turn++) {
        vTaskDelay(pdMS_TO_TICKS(20));
        err = __real_sdmmc_write_sectors(card, src, start_block, block_count);
        ESP_LOGW("eos_fs", "SD writing of %u blocks at %u, try %d: %s", (unsigned)block_count, (unsigned)start_block, turn, esp_err_to_name(err));
    }
    return err;
}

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
    esp_err_t err = eos_board_spi_start();
    if (err != ESP_OK) return err;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = board->spi_host;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = board->sd_cs;
    slot.host_id = board->spi_host;
    return esp_vfs_fat_sdspi_mount(s_mounts[MOUNT_SD].path, &host, &slot, config, &s_card);
}

static esp_err_t mount_sdmmc(const esp_vfs_fat_mount_config_t *config)
{
#if SOC_SDMMC_HOST_SUPPORTED
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    const eos_board_t *board = eos_board();
    (void)board;                            /* the pins are fixed on some chips */
#if SOC_SDMMC_IO_POWER_EXTERNAL
    if (board->sd_ldo) {
        static sd_pwr_ctrl_handle_t power;
        const sd_pwr_ctrl_ldo_config_t config_ldo = { .ldo_chan_id = board->sd_ldo };
        esp_err_t err = power ? ESP_OK : sd_pwr_ctrl_new_on_chip_ldo(&config_ldo, &power);
        if (err != ESP_OK) return err;
        host.slot = SDMMC_HOST_SLOT_0;      /* slot 1 belongs to the radio */
        host.pwr_ctrl_handle = power;
        slot.width = 4;
        slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
        return esp_vfs_fat_sdmmc_mount(s_mounts[MOUNT_SD].path, &host, &slot, config, &s_card);
    }
#endif
#if SOC_SDMMC_USE_GPIO_MATRIX
    if (board->sd_clk >= 0) {
        slot.width = 1;
        slot.clk = board->sd_clk;
        slot.cmd = board->sd_cmd;
        slot.d0 = board->sd_d0;
        slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    }
#endif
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
