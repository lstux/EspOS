/* The file manager. Paths are absolute, below a mount point: /data/... or /sd/... */
#include "eos_web_priv.h"
#include "eos.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define COPY_SIZE 4096
#define PART_SUFFIX ".part"

typedef enum { PATH_ROOT, PATH_MOUNT, PATH_INSIDE, PATH_REFUSED } path_kind_t;

/* Refuses what isn't on a mounted file system, such as the serial ports in /dev */
static path_kind_t resolve(const char *path, char *out)
{
    if (!path || path[0] != '/' || !eos_path_resolve(path, out, EOS_PATH_MAX)) return PATH_REFUSED;
    if (strcmp(out, "/") == 0) return PATH_ROOT;
    const eos_mount_t *mounts;
    size_t count = eos_fs_mounts(&mounts);
    for (size_t i = 0; i < count; i++) {
        const size_t len = strlen(mounts[i].path);
        if (!mounts[i].mounted || strncmp(out, mounts[i].path, len) != 0) continue;
        if (out[len] == '\0') return PATH_MOUNT;
        if (out[len] == '/') return PATH_INSIDE;
    }
    return PATH_REFUSED;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool url_decode(char *text)
{
    char *out = text;
    for (; *text; text++) {
        if (*text != '%') {
            *out++ = *text;
            continue;
        }
        const int high = hex_digit(text[1]);
        const int low = high < 0 ? -1 : hex_digit(text[2]);
        if (low < 0 || high + low == 0) return false;
        *out++ = high << 4 | low;
        text += 2;
    }
    *out = '\0';
    return true;
}

/* The "path" of the query string */
static path_kind_t query_path(httpd_req_t *req, char *out)
{
    path_kind_t kind = PATH_REFUSED;
    char *query = malloc(CONFIG_HTTPD_MAX_URI_LEN + 1), *path = malloc(CONFIG_HTTPD_MAX_URI_LEN + 1);
    if (query && path && httpd_req_get_url_query_str(req, query, CONFIG_HTTPD_MAX_URI_LEN + 1) == ESP_OK
        && httpd_query_key_value(query, "path", path, CONFIG_HTTPD_MAX_URI_LEN + 1) == ESP_OK && url_decode(path)) {
        kind = resolve(path, out);
    }
    free(query);
    free(path);
    return kind;
}

static esp_err_t send_errno(httpd_req_t *req, int error)
{
    switch (error) {
    case ENOENT: return eos_web_send_error(req, "404 Not Found", "missing");
    case EEXIST:
    case ENOTEMPTY: return eos_web_send_error(req, "409 Conflict", "exists");
    case EBUSY:
    case EACCES: return eos_web_send_error(req, "409 Conflict", "busy");
    case ENOSPC: return eos_web_send_error(req, "507 Insufficient Storage", "full");
    case ENOMEM: return eos_web_send_error(req, "503 Service Unavailable", "memory");
    case EINVAL:
    case ENAMETOOLONG: return eos_web_send_error(req, "400 Bad Request", "name");
    default: return eos_web_send_error(req, "500 Internal Server Error", strerror(error));
    }
}

static esp_err_t refuse_path(httpd_req_t *req) { return eos_web_send_error(req, "400 Bad Request", "path"); }

static bool exists(const char *path, struct stat *st) { return stat(path, st) == 0; }

/* Appends "/name" to @a path. @return its previous length, to undo it, or 0 when it is too long */
static size_t enter(char *path, const char *name)
{
    const size_t len = strlen(path);
    if (snprintf(path + len, EOS_PATH_MAX - len, "/%s", name) < (int)(EOS_PATH_MAX - len)) return len;
    path[len] = '\0';
    return 0;
}

/* Sent entry by entry: a directory can hold more than fits in RAM */
esp_err_t eos_web_get_files(httpd_req_t *req)
{
    char path[EOS_PATH_MAX];
    const path_kind_t kind = query_path(req, path);
    if (kind == PATH_REFUSED) return refuse_path(req);
    DIR *dir = opendir(path);
    if (!dir) return send_errno(req, errno);
    if (kind == PATH_ROOT) path[0] = '\0';

    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr_chunk(req, "[");
    bool first = true;
    struct dirent *entry;
    while (err == ESP_OK && (entry = readdir(dir)) != NULL) {
        const bool is_dir = entry->d_type == DT_DIR;
        struct stat st = { 0 };
        if (!is_dir) {
            const size_t len = enter(path, entry->d_name);
            if (len) {
                stat(path, &st);
                path[len] = '\0';
            }
        }
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "name", entry->d_name);
        cJSON_AddBoolToObject(item, "dir", is_dir);
        cJSON_AddNumberToObject(item, "size", st.st_size);
        char *text = cJSON_PrintUnformatted(item);
        cJSON_Delete(item);
        if (!text) {
            err = ESP_ERR_NO_MEM;
            break;
        }
        if (!first) err = httpd_resp_sendstr_chunk(req, ",");
        if (err == ESP_OK) err = httpd_resp_sendstr_chunk(req, text);
        free(text);
        first = false;
    }
    closedir(dir);
    if (err == ESP_OK) err = httpd_resp_sendstr_chunk(req, "]");
    if (err == ESP_OK) err = httpd_resp_send_chunk(req, NULL, 0);
    return err;         /* a failure closes the connection, so the browser knows the list is cut */
}

esp_err_t eos_web_get_file(httpd_req_t *req)
{
    char path[EOS_PATH_MAX];
    if (query_path(req, path) != PATH_INSIDE) return refuse_path(req);
    struct stat st;
    if (!exists(path, &st) || !S_ISREG(st.st_mode)) return send_errno(req, ENOENT);
    char *buf = malloc(COPY_SIZE);
    FILE *file = buf ? fopen(path, "rb") : NULL;
    if (!file) {
        const int error = buf ? errno : ENOMEM;
        free(buf);
        return send_errno(req, error);
    }
    /* Never displayed: a page stored on the card would run with the rights of this one */
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    esp_err_t err = ESP_OK;
    size_t n;
    while (err == ESP_OK && (n = fread(buf, 1, COPY_SIZE, file)) > 0) err = httpd_resp_send_chunk(req, buf, n);
    if (err == ESP_OK) err = ferror(file) ? ESP_FAIL : httpd_resp_send_chunk(req, NULL, 0);
    fclose(file);
    free(buf);
    return err;
}

static bool has_room(const char *path, size_t size)
{
    char mount[16];
    const size_t len = strcspn(path + 1, "/") + 1;
    uint64_t total, used;
    if (snprintf(mount, sizeof(mount), "%.*s", (int)len, path) >= (int)sizeof(mount)) return true;
    return eos_fs_usage(mount, &total, &used) != ESP_OK || total - used >= size;
}

/* @return 0, an errno value, or -1 when the browser stopped sending */
static int receive(httpd_req_t *req, const char *path)
{
    char *buf = malloc(COPY_SIZE);
    if (!buf) return ENOMEM;
    FILE *file = fopen(path, "wb");
    int error = file ? 0 : errno;
    size_t left = req->content_len;
    int timeouts = 0;
    while (error == 0 && left > 0) {
        int n = httpd_req_recv(req, buf, left < COPY_SIZE ? left : COPY_SIZE);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) continue;
        if (n <= 0) {
            error = -1;
        } else if (fwrite(buf, 1, n, file) != n) {
            error = errno ? errno : ENOSPC;
        } else {
            left -= n;
            timeouts = 0;
        }
    }
    if (file && fclose(file) != 0 && error == 0) error = errno ? errno : ENOSPC;
    free(buf);
    return error;
}

/*
 * PUT /api/file?path=...&replace=1, with the content as the body. Other sites can't send a PUT
 * without asking first. The old file stays until the new one is complete.
 */
esp_err_t eos_web_put_file(httpd_req_t *req)
{
    char path[EOS_PATH_MAX], part[EOS_PATH_MAX];
    if (query_path(req, path) != PATH_INSIDE) return refuse_path(req);
    if (snprintf(part, sizeof(part), "%s" PART_SUFFIX, path) >= (int)sizeof(part)) return send_errno(req, ENAMETOOLONG);
    struct stat st;
    const bool replaces = exists(path, &st);
    if (replaces && (S_ISDIR(st.st_mode) || !strstr(req->uri, "&replace=1"))) return send_errno(req, EEXIST);

    int error = has_room(path, req->content_len) ? receive(req, part) : ENOSPC;
    if (error == 0 && replaces && unlink(path) != 0) error = errno;     /* FAT doesn't rename over a file */
    if (error == 0 && rename(part, path) != 0) error = errno;
    if (error != 0) unlink(part);        /* may not exist */
    if (error < 0) return ESP_FAIL;
    if (error > 0) return send_errno(req, error);
    return httpd_resp_sendstr(req, "{}");
}

esp_err_t eos_web_post_mkdir(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    char path[EOS_PATH_MAX];
    const path_kind_t kind = resolve(cJSON_GetStringValue(cJSON_GetObjectItem(json, "path")), path);
    cJSON_Delete(json);
    if (kind != PATH_INSIDE) return refuse_path(req);
    if (mkdir(path, 0755) != 0) return send_errno(req, errno);
    return httpd_resp_sendstr(req, "{}");
}

esp_err_t eos_web_post_rename(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    char from[EOS_PATH_MAX], to[EOS_PATH_MAX];
    const bool valid = resolve(cJSON_GetStringValue(cJSON_GetObjectItem(json, "from")), from) == PATH_INSIDE
        && resolve(cJSON_GetStringValue(cJSON_GetObjectItem(json, "to")), to) == PATH_INSIDE;
    cJSON_Delete(json);
    if (!valid) return refuse_path(req);
    struct stat st;
    if (exists(to, &st)) return send_errno(req, EEXIST);        /* LittleFS would replace it */
    if (rename(from, to) != 0) return send_errno(req, errno);
    return httpd_resp_sendstr(req, "{}");
}

/* @a path is a buffer of EOS_PATH_MAX bytes, shared by all the levels. @return 0 or an errno value */
static int delete_tree(char *path, int depth)
{
    struct stat st;
    if (stat(path, &st) != 0) return errno;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0 ? 0 : errno;
    if (depth == 0) return ENAMETOOLONG;
    /* Opened again after each deletion: a listing doesn't survive changes on every file system */
    while (true) {
        DIR *dir = opendir(path);
        if (!dir) return errno;
        struct dirent *entry = readdir(dir);
        const size_t len = entry ? enter(path, entry->d_name) : 0;
        closedir(dir);
        if (!entry) break;
        if (len == 0) return ENAMETOOLONG;
        const int error = delete_tree(path, depth - 1);
        path[len] = '\0';
        if (error) return error;
    }
    return rmdir(path) == 0 ? 0 : errno;
}

esp_err_t eos_web_post_delete(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    char path[EOS_PATH_MAX];
    const path_kind_t kind = resolve(cJSON_GetStringValue(cJSON_GetObjectItem(json, "path")), path);
    cJSON_Delete(json);
    if (kind != PATH_INSIDE) return refuse_path(req);
    const int error = delete_tree(path, 12);
    if (error) return send_errno(req, error);
    return httpd_resp_sendstr(req, "{}");
}
