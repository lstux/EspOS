#include "eos_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "cJSON.h"
#include "eos_http.h"
#include "mbedtls/sha256.h"

#define KEY "store"
#define SITE "https://lstux.github.io/EspOS/stable/" EOS_BOARD_ID "/store/"
#define LARGEST (4 * 1024 * 1024)

void eos_store_url(char *out, size_t size)
{
    if (eos_config_get(KEY, out, size) != ESP_OK || !out[0]) strlcpy(out, SITE, size);
}

esp_err_t eos_store_set_url(const char *url)
{
    if (!url || !url[0]) {
        eos_config_erase(KEY);
        return ESP_OK;
    }
    if (strlen(url) > 150 || url[strlen(url) - 1] != '/') return ESP_ERR_INVALID_ARG;
    return eos_config_set(KEY, url);
}

/* The id names a file: nothing that could lead out of the apps' folder */
static bool safe(const char *id)
{
    const size_t length = strlen(id);
    return length && length < sizeof(((eos_store_app_t *)0)->id) && strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789-_") == length;
}

static const char *text(const cJSON *object, const char *name)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItem(object, name));
    return value ? value : "";
}

static void icon_path(const char *path, char *out, size_t size)
{
    strlcpy(out, path, size);
    char *dot = strrchr(out, '.');
    if (dot && !strchr(dot, '/')) *dot = '\0';
    strlcat(out, ".icon", size);
}

static void keep_icon(const eos_store_app_t *app, const char *path)
{
    char name[EOS_PATH_MAX];
    if (!app->icon[0]) return;
    icon_path(path, name, sizeof(name));
    FILE *file = fopen(name, "w");
    if (!file) return;
    fprintf(file, "%s %06x %s\n", app->icon, (unsigned)app->color, app->name);
    fclose(file);
}

bool eos_store_icon(const char *path, char icon[8], uint32_t *color, char name[48])
{
    char kept[EOS_PATH_MAX], line[80];
    icon_path(path, kept, sizeof(kept));
    FILE *file = fopen(kept, "r");
    if (!file) return false;
    const bool read = fgets(line, sizeof(line), file) != NULL;
    fclose(file);
    char *space = read ? strchr(line, ' ') : NULL;
    if (!space || space == line || space - line >= 8) return false;
    *space = '\0';
    strlcpy(icon, line, 8);
    char *rest;
    *color = strtoul(space + 1, &rest, 16);
    while (*rest == ' ') rest++;
    rest[strcspn(rest, "\r\n")] = '\0';
    if (*rest) strlcpy(name, rest, 48);
    return true;
}

void eos_store_forget_icon(const char *path)
{
    char name[EOS_PATH_MAX];
    icon_path(path, name, sizeof(name));
    unlink(name);
}

esp_err_t eos_store_list(eos_store_app_t *apps, int *count)
{
    char url[200];
    eos_store_url(url, sizeof(url) - 16);
    strlcat(url, "catalog.json", sizeof(url));
    uint8_t *data = NULL;
    size_t size;
    *count = 0;
    const esp_err_t err = eos_http_get(url, NULL, &data, &size);
    if (err != ESP_OK) return err;
    cJSON *json = cJSON_Parse((const char *)data);
    free(data);
    const cJSON *list = cJSON_GetObjectItem(json, "apps"), *abi = cJSON_GetObjectItem(json, "abi");
    if (!cJSON_IsArray(list)) {
        cJSON_Delete(json);
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (!cJSON_IsNumber(abi) || abi->valueint != EOS_ABI_VERSION) {
        cJSON_Delete(json);
        return ESP_ERR_NOT_SUPPORTED;
    }
    const cJSON *entry;
    cJSON_ArrayForEach(entry, list) {
        const char *id = text(entry, "id"), *sha256 = text(entry, "sha256");
        const cJSON *bytes = cJSON_GetObjectItem(entry, "size"), *about = cJSON_GetObjectItem(entry, "about");
        if (*count >= EOS_STORE_MOST || !safe(id) || strlen(sha256) != 64 || !cJSON_IsNumber(bytes) || bytes->valuedouble <= 0 || bytes->valuedouble > LARGEST) continue;
        eos_store_app_t *app = &apps[(*count)++];
        strlcpy(app->id, id, sizeof(app->id));
        strlcpy(app->name, *text(entry, "name") ? text(entry, "name") : id, sizeof(app->name));
#if CONFIG_EOS_LANGUAGE_FR
        const char *words = text(about, "fr");
#else
        const char *words = "";
#endif
        strlcpy(app->about, *words ? words : text(about, "en"), sizeof(app->about));
        strlcpy(app->sha256, sha256, sizeof(app->sha256));
        app->size = (uint32_t)bytes->valuedouble;
        if (strlen(text(entry, "icon")) < sizeof(app->icon)) strlcpy(app->icon, text(entry, "icon"), sizeof(app->icon));
        else app->icon[0] = '\0';
        app->color = strtoul(text(entry, "color"), NULL, 16);
        /* An app that is already there gets its icon, or its new one */
        static const char *const folders[] = { "/sd/bin", "/data/bin" };
        for (int f = 0; f < 2; f++) {
            char path[EOS_PATH_MAX];
            struct stat info;
            snprintf(path, sizeof(path), "%s/%s.elf", folders[f], app->id);
            if (stat(path, &info) == 0) keep_icon(app, path);
        }
    }
    cJSON_Delete(json);
    return ESP_OK;
}

/* @return true when the file is there and its SHA-256 is this one */
static bool matches(const char *path, const char *sha256)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    uint8_t *part = malloc(4096), digest[32];
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    bool ok = part && mbedtls_sha256_starts(&context, 0) == 0;
    size_t got;
    while (ok && (got = fread(part, 1, 4096, file)) > 0) ok = mbedtls_sha256_update(&context, part, got) == 0;
    ok = ok && !ferror(file) && mbedtls_sha256_finish(&context, digest) == 0;
    mbedtls_sha256_free(&context);
    free(part);
    fclose(file);
    for (int i = 0; ok && i < 32; i++) {
        char hex[3];
        snprintf(hex, sizeof(hex), "%02x", digest[i]);
        ok = hex[0] == sha256[2 * i] && hex[1] == sha256[2 * i + 1];
    }
    return ok;
}

static bool card_there(void)
{
    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    for (size_t i = 0; i < count; i++) {
        if (mounts[i].mounted && !strcmp(mounts[i].path, "/sd")) return true;
    }
    return false;
}

eos_store_state_t eos_store_state(const eos_store_app_t *app, char *path)
{
    static const char *const folders[] = { "/sd/bin", "/data/bin" };
    char found[EOS_PATH_MAX];
    for (int i = 0; i < 2; i++) {
        struct stat info;
        snprintf(found, sizeof(found), "%s/%s.elf", folders[i], app->id);
        if (stat(found, &info) != 0) continue;
        if (path) strlcpy(path, found, EOS_PATH_MAX);
        return (uint32_t)info.st_size == app->size && matches(found, app->sha256) ? EOS_STORE_INSTALLED : EOS_STORE_OUTDATED;
    }
    return EOS_STORE_ABSENT;
}

esp_err_t eos_store_install(const eos_store_app_t *app)
{
    char path[EOS_PATH_MAX], received[EOS_PATH_MAX + 8], url[200];
    if (eos_store_state(app, path) == EOS_STORE_ABSENT) {
        const char *folder = card_there() ? "/sd/bin" : "/data/bin";
        mkdir(folder, 0755);
        snprintf(path, sizeof(path), "%s/%s.elf", folder, app->id);
    }
    /* Not ".elf" until it is checked: nothing lists it or runs it */
    snprintf(received, sizeof(received), "%s.new", path);
    eos_store_url(url, sizeof(url) - 40);
    strlcat(url, app->id, sizeof(url));
    strlcat(url, ".elf", sizeof(url));
    const eos_http_options_t options = { .max_size = LARGEST };
    esp_err_t err = eos_http_download(url, received, &options, NULL);
    if (err == ESP_OK && !matches(received, app->sha256)) err = ESP_ERR_INVALID_CRC;
    if (err == ESP_OK) {
        unlink(path);
        if (rename(received, path) != 0) err = ESP_FAIL;
        else keep_icon(app, path);
    }
    if (err != ESP_OK) unlink(received);
    return err;
}

esp_err_t eos_store_remove(const eos_store_app_t *app)
{
    char path[EOS_PATH_MAX];
    if (eos_store_state(app, path) == EOS_STORE_ABSENT) return ESP_ERR_NOT_FOUND;
    if (unlink(path) != 0) return ESP_FAIL;
    eos_store_forget_icon(path);
    return ESP_OK;
}
