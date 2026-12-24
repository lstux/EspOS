/*
 * GET  /               the page
 * GET  /api/info       board, memory, file systems
 * GET  /api/wifi       WiFi state
 * GET  /api/wifi/scan  networks in range
 * POST /api/wifi       {"ssid": "...", "password": "..."}
 * GET  /api/files      ?path=...  a directory
 * GET  /api/file       ?path=...  the content of a file
 * PUT  /api/file       ?path=...&replace=1  creates or replaces a file with the body
 * POST /api/mkdir      {"path": "..."}
 * POST /api/rename     {"from": "...", "to": "..."}
 * POST /api/delete     {"path": "..."}  also deletes what a directory contains
 * GET  /api/apps       the apps in /data/bin and /sd/bin
 * POST /api/run        {"path": "..."}  starts an app
 * GET  /api/run        what the last app printed, and its state
 * GET  /api/gpio       the free pins
 * POST /api/gpio       {"pin": 26, "mode": "free|in|in_up|in_down|out|pwm", "level": 1, "duty": 50, "frequency": 1000}
 * GET  /api/settings   name on the network, time
 * POST /api/settings   {"hostname": "...", "ntp": "...", "timezone": "..."}, each one optional
 */
#include "eos_web.h"
#include "eos.h"
#include "eos_web_priv.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"

#define MAX_BODY 1536         /* two long paths */

extern const char index_html_start[] asm("_binary_index_html_start");

static bool same_text(const char *a, const char *b)
{
    /* Takes the same time wherever the first difference is */
    const size_t la = strlen(a), lb = strlen(b);
    unsigned diff = la ^ lb;
    for (size_t i = 0; i < la; i++) diff |= (unsigned char)a[i] ^ (unsigned char)b[lb ? i % lb : 0];
    return diff == 0;
}

static bool is_authorized(httpd_req_t *req)
{
    char header[160], given[120], password[EOS_WIFI_PASSWORD_SIZE], expected[80];
    if (httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) != ESP_OK) return false;
    if (strncmp(header, "Basic ", 6) != 0) return false;
    size_t len = 0;
    if (mbedtls_base64_decode((unsigned char *)given, sizeof(given) - 1, &len, (unsigned char *)header + 6, strlen(header + 6)) != 0) return false;
    given[len] = '\0';
    if (eos_password_get(password, sizeof(password)) != ESP_OK) return false;
    snprintf(expected, sizeof(expected), "admin:%s", password);
    if (same_text(given, expected)) return true;
    vTaskDelay(pdMS_TO_TICKS(500));         /* slows down guessing */
    return false;
}

/* Every route goes through here, so none can be left unprotected */
static esp_err_t dispatch(httpd_req_t *req)
{
    if (!is_authorized(req)) {
        httpd_resp_set_status(req, "401 Unauthorized");
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"EspOS\", charset=\"UTF-8\"");
        return httpd_resp_sendstr(req, "Password required");
    }
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    return ((eos_web_handler_t)req->user_ctx)(req);
}

esp_err_t eos_web_send_json(httpd_req_t *req, cJSON *json)
{
    char *text = json ? cJSON_PrintUnformatted(json) : NULL;
    cJSON_Delete(json);
    if (!text) return httpd_resp_send_500(req);
    httpd_resp_set_type(req, "application/json");
    esp_err_t err = httpd_resp_sendstr(req, text);
    free(text);
    return err;
}

esp_err_t eos_web_send_error(httpd_req_t *req, const char *status, const char *message)
{
    httpd_resp_set_status(req, status);
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "error", message);
    return eos_web_send_json(req, json);
}

cJSON *eos_web_read_json(httpd_req_t *req, esp_err_t *err)
{
    /* The browser adds the saved password to requests from other sites too. Those can't send this
     * type without asking first, and EspOS never agrees. */
    char type[40] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type));
    if (strncmp(type, "application/json", 16) != 0) {
        *err = eos_web_send_error(req, "415 Unsupported Media Type", "type");
        return NULL;
    }
    if (req->content_len == 0 || req->content_len > MAX_BODY) {
        *err = eos_web_send_error(req, "400 Bad Request", "size");
        return NULL;
    }
    char *body = malloc(req->content_len + 1);
    if (!body) {
        *err = eos_web_send_error(req, "503 Service Unavailable", "memory");
        return NULL;
    }
    size_t done = 0;
    while (done < req->content_len) {
        int n = httpd_req_recv(req, body + done, req->content_len - done);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (n <= 0) {
            free(body);
            *err = ESP_FAIL;
            return NULL;
        }
        done += n;
    }
    body[done] = '\0';
    cJSON *json = cJSON_Parse(body);
    free(body);
    if (!json) *err = eos_web_send_error(req, "400 Bad Request", "json");
    return json;
}

static esp_err_t get_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, index_html_start);
}

static esp_err_t get_info(httpd_req_t *req)
{
    eos_info_t i;
    eos_info(&i);
    char text[32];
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "version", eos_version());
    cJSON_AddStringToObject(json, "board", i.board);
    snprintf(text, sizeof(text), "%s rev %u.%u", i.chip, i.chip_revision / 100, i.chip_revision % 100);
    cJSON_AddStringToObject(json, "chip", text);
    cJSON_AddNumberToObject(json, "cores", i.cores);
    cJSON_AddNumberToObject(json, "flash", i.flash_size);
    cJSON_AddNumberToObject(json, "ram_free", i.ram_free);
    cJSON_AddNumberToObject(json, "ram_min_free", i.ram_min_free);
    cJSON_AddNumberToObject(json, "exec_largest", i.exec_largest);
    cJSON_AddNumberToObject(json, "uptime", i.uptime_s);
    cJSON *disks = cJSON_AddArrayToObject(json, "disks");
    const eos_mount_t *mounts;
    size_t count = eos_fs_mounts(&mounts);
    for (size_t m = 0; m < count; m++) {
        uint64_t total, used;
        if (!mounts[m].mounted || eos_fs_usage(mounts[m].path, &total, &used) != ESP_OK) continue;
        cJSON *disk = cJSON_CreateObject();
        cJSON_AddStringToObject(disk, "path", mounts[m].path);
        cJSON_AddNumberToObject(disk, "total", total);
        cJSON_AddNumberToObject(disk, "used", used);
        cJSON_AddItemToArray(disks, disk);
    }
    return eos_web_send_json(req, json);
}

static esp_err_t get_wifi(httpd_req_t *req)
{
    static const char *const states[] = { "off", "idle", "connecting", "connected" };
    eos_wifi_status_t s;
    eos_wifi_status(&s);
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "state", states[s.state]);
    cJSON_AddStringToObject(json, "ssid", s.ssid);
    cJSON_AddStringToObject(json, "ip", s.ip);
    cJSON_AddNumberToObject(json, "rssi", s.rssi);
    cJSON_AddNumberToObject(json, "last_error", s.last_error);
    cJSON_AddStringToObject(json, "ap", s.ap_active ? s.ap_ssid : "");
    return eos_web_send_json(req, json);
}

static esp_err_t get_scan(httpd_req_t *req)
{
    uint16_t count = 20;
    eos_wifi_network_t *networks = calloc(count, sizeof(*networks));
    if (!networks) return httpd_resp_send_500(req);
    if (eos_wifi_scan(networks, &count) != ESP_OK) {
        free(networks);
        return eos_web_send_error(req, "503 Service Unavailable", "scan");
    }
    cJSON *json = cJSON_CreateArray();
    for (uint16_t i = 0; i < count; i++) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "ssid", networks[i].ssid);
        cJSON_AddNumberToObject(item, "rssi", networks[i].rssi);
        cJSON_AddBoolToObject(item, "secured", networks[i].secured);
        cJSON_AddItemToArray(json, item);
    }
    free(networks);
    return eos_web_send_json(req, json);
}

static esp_err_t post_wifi(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    const char *ssid = cJSON_GetStringValue(cJSON_GetObjectItem(json, "ssid"));
    const char *password = cJSON_GetStringValue(cJSON_GetObjectItem(json, "password"));
    err = ssid ? eos_wifi_connect(ssid, password ? password : "") : ESP_ERR_INVALID_ARG;
    cJSON_Delete(json);
    if (err == ESP_ERR_INVALID_ARG) return eos_web_send_error(req, "400 Bad Request", "values");
    if (err != ESP_OK) return httpd_resp_send_500(req);
    return get_wifi(req);
}

esp_err_t eos_web_start(void)
{
    static httpd_handle_t server;
    if (server) return ESP_OK;
    static const struct { const char *uri; httpd_method_t method; eos_web_handler_t handler; } routes[] = {
        { "/", HTTP_GET, get_index },
        { "/api/info", HTTP_GET, get_info },
        { "/api/wifi", HTTP_GET, get_wifi },
        { "/api/wifi/scan", HTTP_GET, get_scan },
        { "/api/wifi", HTTP_POST, post_wifi },
        { "/api/files", HTTP_GET, eos_web_get_files },
        { "/api/file", HTTP_GET, eos_web_get_file },
        { "/api/file", HTTP_PUT, eos_web_put_file },
        { "/api/mkdir", HTTP_POST, eos_web_post_mkdir },
        { "/api/rename", HTTP_POST, eos_web_post_rename },
        { "/api/delete", HTTP_POST, eos_web_post_delete },
        { "/api/apps", HTTP_GET, eos_web_get_apps },
        { "/api/run", HTTP_GET, eos_web_get_run },
        { "/api/run", HTTP_POST, eos_web_post_run },
        { "/api/gpio", HTTP_GET, eos_web_get_gpio },
        { "/api/gpio", HTTP_POST, eos_web_post_gpio },
        { "/api/settings", HTTP_GET, eos_web_get_settings },
        { "/api/settings", HTTP_POST, eos_web_post_settings },
    };
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.lru_purge_enable = true;
    config.max_uri_handlers = sizeof(routes) / sizeof(routes[0]);
    esp_err_t err = eos_web_apps_init();
    if (err == ESP_OK) err = httpd_start(&server, &config);
    if (err != ESP_OK) return err;
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        const httpd_uri_t uri = { .uri = routes[i].uri, .method = routes[i].method, .handler = dispatch, .user_ctx = (void *)routes[i].handler };
        err = httpd_register_uri_handler(server, &uri);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
