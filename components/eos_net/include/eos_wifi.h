#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EOS_WIFI_SSID_SIZE 33
#define EOS_WIFI_PASSWORD_SIZE 65

typedef enum {
    EOS_WIFI_OFF,
    EOS_WIFI_IDLE,              /* no network saved */
    EOS_WIFI_CONNECTING,        /* also while waiting to retry */
    EOS_WIFI_CONNECTED,
} eos_wifi_state_t;

typedef struct {
    eos_wifi_state_t state;
    char ssid[EOS_WIFI_SSID_SIZE];
    char ip[16];
    int8_t rssi;
    uint8_t last_error;         /* wifi_err_reason_t of the last failure, 0 if none */
    bool ap_active;             /* the board's own access point */
    char ap_ssid[EOS_WIFI_SSID_SIZE];
    char ap_ip[16];
} eos_wifi_status_t;

typedef struct {
    char ssid[EOS_WIFI_SSID_SIZE];
    int8_t rssi;
    uint8_t channel;
    bool secured;
} eos_wifi_network_t;

/**
 * Starts WiFi: joins the saved network, or opens the board's own access point when there is none.
 * Safe to call more than once.
 */
esp_err_t eos_wifi_start(void);
/** On a board where another chip has the radio: the version of its firmware, or "no answer". @return false on the others. */
bool eos_wifi_chip(char *out, size_t size);
void eos_wifi_status(eos_wifi_status_t *out);
/** @param[in,out] count the size of @a out, then the number of networks, strongest first */
esp_err_t eos_wifi_scan(eos_wifi_network_t *out, uint16_t *count);
/** Saves the network and joins it. Returns right away, see eos_wifi_status(). */
esp_err_t eos_wifi_connect(const char *ssid, const char *password);
esp_err_t eos_wifi_forget(void);

/** The password of the web pages and of the access point: created on first use. */
esp_err_t eos_password_get(char *out, size_t size);
/** 8 to 63 printable ASCII characters. The access point uses it from the next boot. */
esp_err_t eos_password_set(const char *password);

#ifdef __cplusplus
}
#endif
