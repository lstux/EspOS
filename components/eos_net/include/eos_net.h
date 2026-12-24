/* The name of the board on the local network (mDNS) and its clock (NTP). */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EOS_HOSTNAME_SIZE 33
#define EOS_NTP_SERVER_SIZE 65
#define EOS_TIMEZONE_SIZE 65

/** Applies the saved settings. Call after eos_wifi_start(). */
esp_err_t eos_net_start(void);

typedef struct {
    char hostname[EOS_HOSTNAME_SIZE];       /* answers to <hostname>.local */
    char ntp_server[EOS_NTP_SERVER_SIZE];   /* empty when turned off */
    char timezone[EOS_TIMEZONE_SIZE];       /* in the format of the TZ variable */
    bool time_synced;                       /* since the board started */
} eos_net_settings_t;

void eos_net_get(eos_net_settings_t *out);
/** 1 to 32 letters, digits and "-", which can't be first or last. */
esp_err_t eos_net_set_hostname(const char *name);
/** An empty name turns the synchronisation off. */
esp_err_t eos_net_set_ntp_server(const char *server);
esp_err_t eos_net_set_timezone(const char *timezone);

#ifdef __cplusplus
}
#endif
