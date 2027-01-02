#include "eos_update.h"
#include "eos_versions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "eos.h"
#include "eos_http.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "mbedtls/sha256.h"

#define KEY "update"
#define SITE "https://lstux.github.io/EspOS/stable/" EOS_BOARD_ID "/"
#define SLOT "os_slot"          /* the place of the version that last worked */
#define NEXT "os_next"          /* the place of the one that was just written */
#define PART 4096

static const esp_partition_t *place(const char *label)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, label);
}

bool eos_update_supported(void) { return place("os") && place("os2"); }

void eos_update_url(char *out, size_t size)
{
    if (eos_config_get(KEY, out, size) != ESP_OK || !out[0]) strlcpy(out, SITE, size);
}

esp_err_t eos_update_set_url(const char *url)
{
    if (!url || !url[0]) {
        eos_config_erase(KEY);
        return ESP_OK;
    }
    if (strlen(url) > 150 || url[strlen(url) - 1] != '/') return ESP_ERR_INVALID_ARG;
    return eos_config_set(KEY, url);
}

esp_err_t eos_update_check(eos_update_t *out)
{
    memset(out, 0, sizeof(*out));
    char url[200];
    eos_update_url(url, sizeof(url) - 16);
    strlcat(url, "manifest.json", sizeof(url));
    uint8_t *data = NULL;
    size_t length;
    const esp_err_t err = eos_http_get(url, NULL, &data, &length);
    if (err != ESP_OK) return err;
    cJSON *json = cJSON_Parse((const char *)data);
    free(data);
    const char *version = cJSON_GetStringValue(cJSON_GetObjectItem(json, "version"));
    const cJSON *parts = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(json, "builds"), 0), "parts"), *part;
    cJSON_ArrayForEach(part, parts) {
        const char *path = cJSON_GetStringValue(cJSON_GetObjectItem(part, "path"));
        const char *sha256 = cJSON_GetStringValue(cJSON_GetObjectItem(part, "sha256"));
        const cJSON *size = cJSON_GetObjectItem(part, "size");
        if (!path || strcmp(path, "espos.bin") || !sha256 || strlen(sha256) != 64 || !cJSON_IsNumber(size) || !version) continue;
        strlcpy(out->version, version, sizeof(out->version));
        strlcpy(out->sha256, sha256, sizeof(out->sha256));
        out->size = (uint32_t)size->valuedouble;
        out->newer = eos_version_newer(version, eos_version());
    }
    cJSON_Delete(json);
    return out->size ? ESP_OK : ESP_ERR_NOT_FOUND;
}

static bool same_hash(const uint8_t digest[32], const char *hex)
{
    for (int i = 0; i < 32; i++) {
        char two[3];
        snprintf(two, sizeof(two), "%02x", digest[i]);
        if (two[0] != hex[2 * i] || two[1] != hex[2 * i + 1]) return false;
    }
    return true;
}

/* The body of the answer, into flash and into the hash, as it comes */
static esp_err_t receive(esp_http_client_handle_t client, const eos_update_t *update, esp_ota_handle_t ota,
                         void (*progress)(int percent, void *context), void *context)
{
    uint8_t *part = malloc(PART), digest[32];
    mbedtls_sha256_context hash;
    mbedtls_sha256_init(&hash);
    esp_err_t err = part && mbedtls_sha256_starts(&hash, 0) == 0 ? ESP_OK : ESP_ERR_NO_MEM;
    uint32_t done = 0;
    int shown = -1;
    while (err == ESP_OK) {
        const int got = esp_http_client_read(client, (char *)part, PART);
        if (got < 0) err = ESP_FAIL;
        if (got <= 0) break;
        if (done + got > update->size) err = ESP_ERR_INVALID_CRC;
        else if (mbedtls_sha256_update(&hash, part, got) != 0) err = ESP_FAIL;
        else err = esp_ota_write(ota, part, got);
        done += got;
        const int percent = (int)(100ull * done / update->size);
        if (progress && err == ESP_OK && percent != shown) progress(shown = percent, context);
    }
    if (err == ESP_OK && done < update->size) err = ESP_FAIL;
    if (err == ESP_OK && (mbedtls_sha256_finish(&hash, digest) != 0 || !same_hash(digest, update->sha256))) err = ESP_ERR_INVALID_CRC;
    mbedtls_sha256_free(&hash);
    free(part);
    return err;
}

esp_err_t eos_update_install(const eos_update_t *update, void (*progress)(int percent, void *context), void *context)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!eos_update_supported() || !running) return ESP_ERR_NOT_SUPPORTED;
    const esp_partition_t *target = place(strcmp(running->label, "os") ? "os" : "os2");
    if (!update->size || update->size > target->size) return ESP_ERR_INVALID_SIZE;

    char url[200];
    eos_update_url(url, sizeof(url) - 12);
    strlcat(url, "espos.bin", sizeof(url));
    const esp_http_client_config_t config = {
        .url = url, .user_agent = "EspOS", .timeout_ms = 15000, .buffer_size = PART, .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_FAIL;
    for (int hop = 0; hop < 5; hop++) {
        if (esp_http_client_open(client, 0) != ESP_OK || esp_http_client_fetch_headers(client) < 0) break;
        const int status = esp_http_client_get_status_code(client);
        if (status == 200) {
            err = ESP_OK;
            break;
        }
        if (status < 301 || status > 308 || esp_http_client_set_redirection(client) != ESP_OK) {
            err = ESP_ERR_NOT_FOUND;
            break;
        }
        esp_http_client_close(client);
    }
    if (err == ESP_OK) {
        esp_ota_handle_t ota;
        err = esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &ota);
        if (err == ESP_OK) {
            err = receive(client, update, ota, progress, context);
            if (err == ESP_OK) err = esp_ota_end(ota);          /* checks the image as the bootloader will */
            else esp_ota_abort(ota);
        }
    }
    esp_http_client_cleanup(client);
    if (err == ESP_OK) err = eos_config_set(NEXT, target->label);
    if (err == ESP_OK) err = esp_ota_set_boot_partition(target);
    return err;
}

/* The slot of the settings, when it names one of the system's */
static bool read_place(const char *key, char out[8])
{
    return eos_config_get(key, out, 8) == ESP_OK && (!strcmp(out, "os") || !strcmp(out, "os2"));
}

void eos_update_boot(void)
{
    /* A standalone app built before there were two places comes back to "os", whatever runs the system */
    const esp_partition_t *running = esp_ota_get_running_partition();
    char wanted[8], next[8];
    if (!eos_update_supported() || !running || !read_place(SLOT, wanted) || !strcmp(wanted, running->label)) return;
    if (read_place(NEXT, next) && !strcmp(next, running->label)) return;         /* a new version on its first start */
    esp_app_desc_t app;
    const esp_partition_t *other = place(wanted);
    if (!other || esp_ota_get_partition_description(other, &app) != ESP_OK) return;
    esp_ota_mark_app_valid_cancel_rollback();
    if (esp_ota_set_boot_partition(other) == ESP_OK) esp_restart();
}

/*
 * A version that didn't start is left in its place, and standalone apps installed before come back to "os", whatever
 * is there: the one that works takes its place, so that both hold a system that starts.
 */
static void replace_failed(const esp_partition_t *running, const char *label)
{
    const esp_partition_t *failed = place(label);
    uint8_t *part = malloc(PART);
    esp_ota_handle_t ota;
    if (!failed || !part || running->size > failed->size || esp_ota_begin(failed, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) {
        free(part);
        return;
    }
    esp_err_t err = ESP_OK;
    for (size_t at = 0; at < running->size && err == ESP_OK; at += PART) {
        err = esp_partition_read(running, at, part, PART);
        if (err == ESP_OK) err = esp_ota_write(ota, part, PART);
    }
    free(part);
    if (err == ESP_OK) esp_ota_end(ota);        /* the bytes after the image are not looked at */
    else esp_ota_abort(ota);
}

void eos_update_started(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_mark_app_valid_cancel_rollback();
    if (!eos_update_supported() || !running || (strcmp(running->label, "os") && strcmp(running->label, "os2"))) return;
    char kept[8], next[8];
    if (!read_place(SLOT, kept) || strcmp(kept, running->label)) eos_config_set(SLOT, running->label);
    if (read_place(NEXT, next) && strcmp(next, running->label)) {
        printf("The update did not start: back to EspOS %s\n", eos_version());
        replace_failed(running, next);
    }
    eos_config_erase(NEXT);
}
