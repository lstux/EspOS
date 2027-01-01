#include "eos_apps.h"
#include "eos.h"
#include "eos_app_symbols.h"
#include "eos_gfx.h"
#include "eos_input.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#if CONFIG_EOS_UI_HUGE
#include "eos_lv.h"
#endif
#include "esp_app_format.h"
#include "esp_elf.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define SHA_SIZE 32
#define COPY_SIZE 4096

esp_err_t eos_apps_init(void)
{
#if CONFIG_EOS_UI_HUGE
    if (eos_app_symbols_lv_register() != 0) return ESP_FAIL;
#endif
    return eos_app_symbols_register() == 0 ? ESP_OK : ESP_FAIL;
}

static bool is_file(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool eos_apps_find(const char *name, char *out, size_t size)
{
    static const char *const dirs[] = { "", "/data/bin/", "/sd/bin/" };
    static const char *const suffixes[] = { "", ".elf" };
    const size_t dir_count = strchr(name, '/') ? 1 : 3;
    for (size_t d = 0; d < dir_count; d++) {
        for (size_t s = 0; s < 2; s++) {
            char path[EOS_PATH_MAX];
            if (snprintf(path, sizeof(path), "%s%s%s", dirs[d], name, suffixes[s]) >= (int)sizeof(path)) continue;
            if (eos_path_resolve(path, out, size) && is_file(out)) return true;
        }
    }
    return false;
}

/* ---- ELF modules ---- */

typedef struct {
    FILE *file;
    size_t size;
} file_source_t;

static size_t source_size(void *ctx) { return ((file_source_t *)ctx)->size; }

static int source_read(void *ctx, size_t offset, void *buf, size_t len)
{
    FILE *f = ((file_source_t *)ctx)->file;
    if (fseek(f, offset, SEEK_SET) != 0) return -EIO;
    return fread(buf, 1, len, f) == len ? 0 : -EIO;
}

static void source_close(void *ctx) { fclose(((file_source_t *)ctx)->file); }

esp_err_t eos_apps_run_elf(const char *path, int argc, char **argv, int *ret)
{
    struct stat st;
    if (stat(path, &st) != 0) return ESP_ERR_NOT_FOUND;
    file_source_t file = { .file = fopen(path, "rb"), .size = st.st_size };
    if (!file.file) return ESP_ERR_NOT_FOUND;

    esp_elf_t elf;
    if (esp_elf_init(&elf) != 0) {
        fclose(file.file);
        return ESP_ERR_NO_MEM;
    }
    /* Reads the file piece by piece: only the code and data of the app have to fit in RAM */
    const elf_source_t source = { .size = source_size, .read = source_read, .close = source_close, .ctx = &file };
    int err = esp_elf_relocate_source(&elf, &source);
    if (err == 0 && !elf.entry) err = -EINVAL;
    if (err == 0) {
        /* Called directly, because esp_elf_request() drops the return value */
        *ret = elf.entry(argc, argv);
        eos_gfx_end();
#if CONFIG_EOS_UI_HUGE
        eos_lv_end();
#endif
        eos_key_grab(false);
    }
    esp_elf_deinit(&elf);
    if (err == 0) return ESP_OK;
    return err == -ENOMEM ? ESP_ERR_NO_MEM : ESP_ERR_INVALID_ARG;
}

/* ---- List ---- */

static bool has_suffix(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcasecmp(s + a - b, suffix) == 0;
}

static void list_dir(const char *dir_path, eos_apps_visit_t visit, void *ctx)
{
    DIR *dir = opendir(dir_path);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const bool standalone = has_suffix(entry->d_name, ".bin");
        if (!standalone && !has_suffix(entry->d_name, ".elf")) continue;
        char path[EOS_PATH_MAX];
        if (snprintf(path, sizeof(path), "%s/%s", dir_path, entry->d_name) < (int)sizeof(path)) visit(path, standalone, ctx);
    }
    closedir(dir);
}

void eos_apps_list(eos_apps_visit_t visit, void *ctx)
{
    list_dir("/data/bin", visit, ctx);
    list_dir("/sd/bin", visit, ctx);
}

/* ---- Standalone images ---- */

/* An image ends with the SHA-256 of what precedes it */
static bool already_installed(FILE *f, long size, const esp_partition_t *app)
{
    uint8_t wanted[SHA_SIZE], installed[SHA_SIZE];
    if (fseek(f, size - SHA_SIZE, SEEK_SET) != 0 || fread(wanted, 1, SHA_SIZE, f) != SHA_SIZE) return false;
    return esp_partition_get_sha256(app, installed) == ESP_OK && memcmp(wanted, installed, SHA_SIZE) == 0;
}

static esp_err_t copy_image(FILE *f, long size, const esp_partition_t *app)
{
    uint8_t *buf = malloc(COPY_SIZE);
    if (!buf) return ESP_ERR_NO_MEM;
    esp_ota_handle_t ota;
    esp_err_t err = esp_ota_begin(app, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    if (err != ESP_OK) {
        free(buf);
        return err;
    }
    rewind(f);
    long done = 0;
    int shown = -1;
    while (done < size) {
        size_t n = fread(buf, 1, COPY_SIZE, f);
        if (n == 0) { err = ESP_FAIL; break; }
        err = esp_ota_write(ota, buf, n);
        if (err != ESP_OK) break;
        done += n;
        int percent = (int)(100LL * done / size);
        if (percent / 10 != shown) {
            shown = percent / 10;
            printf("\rInstalling: %d%%", percent);
            fflush(stdout);
        }
    }
    printf("\n");
    free(buf);
    if (err != ESP_OK) {
        esp_ota_abort(ota);
        return err;
    }
    return esp_ota_end(ota);        /* checks the image and its hash */
}

esp_err_t eos_apps_run_image(const char *path)
{
    const esp_partition_t *app = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, "app");
    if (!app) return ESP_ERR_NOT_SUPPORTED;
    struct stat st;
    if (stat(path, &st) != 0) return ESP_ERR_NOT_FOUND;
    if (st.st_size > app->size) return ESP_ERR_INVALID_SIZE;

    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    /* Checked before anything is erased */
    esp_image_header_t header;
    esp_err_t err = ESP_OK;
    if (st.st_size < (long)sizeof(header) + SHA_SIZE || fread(&header, 1, sizeof(header), f) != sizeof(header)
        || header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) {
        err = ESP_ERR_INVALID_ARG;
    } else if (!already_installed(f, st.st_size, app)) {
        err = copy_image(f, st.st_size, app);
    }
    fclose(f);
    if (err == ESP_OK) err = esp_ota_set_boot_partition(app);
    if (err != ESP_OK) return err;

    printf("Starting %s. Reset the board to return to EspOS.\n", path);
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
}
