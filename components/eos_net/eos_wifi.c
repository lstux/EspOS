#include "eos_wifi.h"
#include "eos.h"
#include "sdkconfig.h"

#if !CONFIG_EOS_BOARD_QEMU

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#if CONFIG_ESP_HOSTED
#include "esp_hosted.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define KEY_SSID "wifi_ssid"
#define KEY_PASSWORD "wifi_pass"
/* Failures in a row before the access point opens, so that a changed router can't lock the user out */
#define AP_AFTER_FAILURES 5
#define RETRY_MAX_S 30
/* Leaves the web page time to show the new address before its access point closes */
#define AP_LINGER_S 60

static const char *TAG = "eos_wifi";
static SemaphoreHandle_t s_lock;            /* guards the state below */
static eos_wifi_state_t s_state = EOS_WIFI_OFF;
static char s_ssid[EOS_WIFI_SSID_SIZE];
static char s_ip[16];
static uint8_t s_last_error;
static int s_failures;
static bool s_ap;
static char s_ap_ssid[EOS_WIFI_SSID_SIZE];
static esp_netif_t *s_ap_netif;
static esp_timer_handle_t s_retry_timer, s_ap_timer;

static void lock(void) { xSemaphoreTake(s_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_lock); }

static esp_err_t open_ap(void)
{
    if (s_ap) return ESP_OK;
    wifi_config_t config = { .ap = { .max_connection = 4, .authmode = WIFI_AUTH_WPA2_PSK, .channel = 1 } };
    char password[EOS_WIFI_PASSWORD_SIZE];
    esp_err_t err = eos_password_get(password, sizeof(password));
    if (err != ESP_OK) return err;
    memcpy(config.ap.password, password, strlen(password));
    memcpy(config.ap.ssid, s_ap_ssid, strlen(s_ap_ssid));
    config.ap.ssid_len = strlen(s_ap_ssid);

    err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &config);
    s_ap = err == ESP_OK;
    if (err != ESP_OK) ESP_LOGE(TAG, "cannot open the access point: %s", esp_err_to_name(err));
    return err;
}

static void on_ap_timer(void *arg)
{
    lock();
    if (s_ap && s_state == EOS_WIFI_CONNECTED && esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK) s_ap = false;
    unlock();
}

static void on_retry_timer(void *arg)
{
    lock();
    if (s_state == EOS_WIFI_CONNECTING) esp_wifi_connect();
    unlock();
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    lock();
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *event = data;
        s_ip[0] = '\0';
        if (s_state != EOS_WIFI_IDLE) {
            s_state = EOS_WIFI_CONNECTING;
            /* Also sent when we leave a network ourselves, so it isn't worth showing. It still has to be
             * retried: a router that shuts down uses the same code. */
            if (event->reason != WIFI_REASON_ASSOC_LEAVE) s_last_error = event->reason;
            s_failures++;
            if (s_failures >= AP_AFTER_FAILURES) open_ap();
            int delay_s = s_failures < RETRY_MAX_S ? s_failures : RETRY_MAX_S;
            esp_timer_stop(s_retry_timer);
            esp_timer_start_once(s_retry_timer, delay_s * 1000000LL);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&event->ip_info.ip));
        s_state = EOS_WIFI_CONNECTED;
        s_last_error = 0;
        s_failures = 0;
        if (s_ap) {
            esp_timer_stop(s_ap_timer);
            esp_timer_start_once(s_ap_timer, AP_LINGER_S * 1000000LL);
        }
    }
    unlock();
}

/* Call with the lock held */
static esp_err_t join(const char *ssid, const char *password)
{
    wifi_config_t config = { 0 };
    memcpy(config.sta.ssid, ssid, strlen(ssid));
    memcpy(config.sta.password, password, strlen(password));
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;

    esp_timer_stop(s_retry_timer);
    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (err != ESP_OK) return err;
    strlcpy(s_ssid, ssid, sizeof(s_ssid));
    s_ip[0] = '\0';
    s_state = EOS_WIFI_CONNECTING;
    s_last_error = 0;
    s_failures = 0;
    /* A little later, as the disconnection above has to finish first */
    return esp_timer_start_once(s_retry_timer, 200000);
}

static esp_err_t start_radio(void)
{
    esp_err_t err = esp_netif_init();
    if (err != ESP_OK) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    esp_netif_create_default_wifi_sta();
    s_ap_netif = esp_netif_create_default_wifi_ap();

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if ((err = esp_wifi_init(&init)) != ESP_OK) return err;
    /* EspOS keeps the settings itself */
    if ((err = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK) return err;
    if ((err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL)) != ESP_OK) return err;
    if ((err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL)) != ESP_OK) return err;
    const esp_timer_create_args_t retry = { .callback = on_retry_timer, .name = "wifi_retry" };
    if ((err = esp_timer_create(&retry, &s_retry_timer)) != ESP_OK) return err;
    const esp_timer_create_args_t ap = { .callback = on_ap_timer, .name = "wifi_ap" };
    if ((err = esp_timer_create(&ap, &s_ap_timer)) != ESP_OK) return err;
    if ((err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK) return err;
    return esp_wifi_start();
}

esp_err_t eos_wifi_start(void)
{
    if (s_state != EOS_WIFI_OFF) return ESP_OK;
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

    uint8_t mac[6];
#if CONFIG_ESP_WIFI_REMOTE_ENABLED
    esp_efuse_mac_get_default(mac);         /* the radio is in another chip */
#else
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
#endif
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "EspOS-%02X%02X", mac[4], mac[5]);

    esp_err_t err = start_radio();
    if (err != ESP_OK) return err;

    char ssid[EOS_WIFI_SSID_SIZE], password[EOS_WIFI_PASSWORD_SIZE] = "";
    lock();
    if (eos_config_get(KEY_SSID, ssid, sizeof(ssid)) == ESP_OK) {
        eos_config_get(KEY_PASSWORD, password, sizeof(password));
        err = join(ssid, password);
    } else {
        s_state = EOS_WIFI_IDLE;
        err = open_ap();
    }
    unlock();
    return err;
}

bool eos_wifi_chip(char *out, size_t size)
{
#if CONFIG_ESP_HOSTED
    esp_hosted_coprocessor_fwver_t version = { 0 };
    if (s_state == EOS_WIFI_OFF || esp_hosted_get_coprocessor_fwversion(&version) != ESP_OK) strlcpy(out, "no answer", size);
    else snprintf(out, size, "ESP-Hosted %u.%u.%u", (unsigned)version.major1, (unsigned)version.minor1, (unsigned)version.patch1);
    return true;
#else
    return false;
#endif
}

void eos_wifi_status(eos_wifi_status_t *out)
{
    memset(out, 0, sizeof(*out));
    if (s_state == EOS_WIFI_OFF) return;
    lock();
    out->state = s_state;
    out->last_error = s_last_error;
    out->ap_active = s_ap;
    strlcpy(out->ssid, s_ssid, sizeof(out->ssid));
    strlcpy(out->ip, s_ip, sizeof(out->ip));
    strlcpy(out->ap_ssid, s_ap_ssid, sizeof(out->ap_ssid));
    unlock();

    wifi_ap_record_t ap;
    if (out->state == EOS_WIFI_CONNECTED && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) out->rssi = ap.rssi;
    esp_netif_ip_info_t ip;
    if (out->ap_active && esp_netif_get_ip_info(s_ap_netif, &ip) == ESP_OK) {
        snprintf(out->ap_ip, sizeof(out->ap_ip), IPSTR, IP2STR(&ip.ip));
    }
}

esp_err_t eos_wifi_scan(eos_wifi_network_t *out, uint16_t *count)
{
    const uint16_t max = *count;
    *count = 0;
    if (s_state == EOS_WIFI_OFF) return ESP_ERR_INVALID_STATE;
    /* Fails while a connection attempt is running: the driver can't do both */
    esp_err_t err = esp_wifi_scan_start(NULL, true);
    if (err != ESP_OK) return err;
    wifi_ap_record_t *records = calloc(max, sizeof(*records));
    if (!records) {
        esp_wifi_clear_ap_list();
        return ESP_ERR_NO_MEM;
    }
    uint16_t found = max;
    err = esp_wifi_scan_get_ap_records(&found, records);
    if (err == ESP_OK) {
        for (uint16_t i = 0; i < found; i++) {
            strlcpy(out[i].ssid, (const char *)records[i].ssid, sizeof(out[i].ssid));
            out[i].rssi = records[i].rssi;
            out[i].channel = records[i].primary;
            out[i].secured = records[i].authmode != WIFI_AUTH_OPEN;
        }
        *count = found;
    }
    free(records);
    return err;
}

esp_err_t eos_wifi_connect(const char *ssid, const char *password)
{
    const size_t ssid_len = strlen(ssid), password_len = strlen(password);
    if (ssid_len == 0 || ssid_len > 32) return ESP_ERR_INVALID_ARG;
    if (password_len > 64 || (password_len > 0 && password_len < 8)) return ESP_ERR_INVALID_ARG;
    if (s_state == EOS_WIFI_OFF) return ESP_ERR_INVALID_STATE;
    esp_err_t err = eos_config_set(KEY_SSID, ssid);
    if (err == ESP_OK) err = eos_config_set(KEY_PASSWORD, password);
    if (err != ESP_OK) return err;
    lock();
    err = join(ssid, password);
    unlock();
    return err;
}

esp_err_t eos_wifi_forget(void)
{
    if (s_state == EOS_WIFI_OFF) return ESP_ERR_INVALID_STATE;
    esp_err_t err = eos_config_erase(KEY_SSID);
    if (err == ESP_OK) err = eos_config_erase(KEY_PASSWORD);
    if (err != ESP_OK) return err;
    lock();
    s_state = EOS_WIFI_IDLE;
    s_ssid[0] = s_ip[0] = '\0';
    esp_timer_stop(s_retry_timer);
    esp_wifi_disconnect();
    err = open_ap();
    unlock();
    return err;
}

#endif
