#include "eos_net.h"
#include "eos.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "mdns.h"

#define KEY_HOSTNAME "hostname"
#define KEY_NTP "ntp"
#define KEY_TIMEZONE "timezone"
#define DEFAULT_HOSTNAME "espos"
#define DEFAULT_NTP "pool.ntp.org"
#define DEFAULT_TIMEZONE "CET-1CEST,M3.5.0,M10.5.0/3"     /* Paris */

static eos_net_settings_t s_settings;
static char s_sntp_server[EOS_NTP_SERVER_SIZE];         /* the SNTP client keeps a pointer to it */
static bool s_sntp_runs;
static volatile bool s_synced;
static SemaphoreHandle_t s_lock;

static void on_time(struct timeval *tv) { s_synced = true; }

/* Call with the lock held */
static esp_err_t apply_ntp(void)
{
    if (s_sntp_runs) esp_netif_sntp_deinit();
    s_sntp_runs = false;
    s_synced = false;
    strcpy(s_sntp_server, s_settings.ntp_server);
    if (!s_sntp_server[0]) return ESP_OK;
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(s_sntp_server);
    config.sync_cb = on_time;
    config.wait_for_sync = false;
    esp_err_t err = esp_netif_sntp_init(&config);
    s_sntp_runs = err == ESP_OK;
    return err;
}

static void apply_timezone(void)
{
    setenv("TZ", s_settings.timezone, 1);
    tzset();
}

static esp_netif_t *next_netif(esp_netif_t *netif) { return esp_netif_next_unsafe(netif); }

/* The router shows this name too, from the next connection */
static void set_dhcp_name(void)
{
    for (esp_netif_t *netif = next_netif(NULL); netif; netif = next_netif(netif)) esp_netif_set_hostname(netif, s_settings.hostname);
}

static void load(const char *key, char *out, size_t size, const char *fallback)
{
    if (eos_config_get(key, out, size) != ESP_OK) strlcpy(out, fallback, size);
}

esp_err_t eos_net_start(void)
{
    if (s_lock) return ESP_OK;
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    load(KEY_HOSTNAME, s_settings.hostname, sizeof(s_settings.hostname), DEFAULT_HOSTNAME);
    load(KEY_NTP, s_settings.ntp_server, sizeof(s_settings.ntp_server), DEFAULT_NTP);
    load(KEY_TIMEZONE, s_settings.timezone, sizeof(s_settings.timezone), DEFAULT_TIMEZONE);
    apply_timezone();
    set_dhcp_name();
    esp_err_t ntp_err = apply_ntp();
    esp_err_t err = mdns_init();
    if (err == ESP_OK) err = mdns_hostname_set(s_settings.hostname);
    if (err == ESP_OK) err = mdns_instance_name_set("EspOS");
    if (err == ESP_OK) err = mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0);
    return err == ESP_OK ? ntp_err : err;
}

void eos_net_get(eos_net_settings_t *out)
{
    if (!s_lock) {
        memset(out, 0, sizeof(*out));
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_settings;
    xSemaphoreGive(s_lock);
    out->time_synced = s_synced;
}

/* Saves a checked value, then takes the lock when it succeeds */
static esp_err_t save(const char *key, char *setting, const char *value)
{
    if (!s_lock) return ESP_ERR_INVALID_STATE;
    esp_err_t err = eos_config_set(key, value);
    if (err != ESP_OK) return err;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    strcpy(setting, value);
    return ESP_OK;
}

static bool is_plain(const char *text, size_t size)
{
    if (strlen(text) >= size) return false;
    for (; *text; text++) {
        if (*text <= ' ' || *text > '~') return false;
    }
    return true;
}

esp_err_t eos_net_set_hostname(const char *name)
{
    char lower[EOS_HOSTNAME_SIZE];
    const size_t len = strlen(name);
    if (len == 0 || len >= sizeof(lower) || name[0] == '-' || name[len - 1] == '-') return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i <= len; i++) {
        const unsigned char c = name[i];
        if (c && c != '-' && (c > '~' || !isalnum(c))) return ESP_ERR_INVALID_ARG;
        lower[i] = tolower(c);
    }
    esp_err_t err = save(KEY_HOSTNAME, s_settings.hostname, lower);
    if (err != ESP_OK) return err;
    set_dhcp_name();
    err = mdns_hostname_set(lower);
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t eos_net_set_ntp_server(const char *server)
{
    if (!is_plain(server, EOS_NTP_SERVER_SIZE)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = save(KEY_NTP, s_settings.ntp_server, server);
    if (err != ESP_OK) return err;
    err = apply_ntp();
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t eos_net_set_timezone(const char *timezone)
{
    if (!timezone[0] || !is_plain(timezone, EOS_TIMEZONE_SIZE)) return ESP_ERR_INVALID_ARG;
    esp_err_t err = save(KEY_TIMEZONE, s_settings.timezone, timezone);
    if (err != ESP_OK) return err;
    apply_timezone();
    xSemaphoreGive(s_lock);
    return ESP_OK;
}
