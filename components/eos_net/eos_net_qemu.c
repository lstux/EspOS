/*
 * The emulator has no radio. This stands in for eos_wifi.c: Ethernet gives the web pages a network,
 * and the WiFi functions keep their settings and answer with made-up networks.
 */
#include "eos.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <string.h>
#include "esp_check.h"
#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"

static eos_wifi_status_t s_status;

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    snprintf(s_status.ip, sizeof(s_status.ip), IPSTR, IP2STR(&((ip_event_got_ip_t *)data)->ip_info.ip));
}

esp_err_t eos_wifi_start(void)
{
    if (s_status.state != EOS_WIFI_OFF) return ESP_OK;
    /* The simulated chip has no multicast filter: the errors would land in the middle of what the shell prints */
    esp_log_level_set("esp_eth", ESP_LOG_NONE);
    esp_log_level_set("esp_eth.netif.netif_glue", ESP_LOG_NONE);
    esp_log_level_set("esp_netif_lwip", ESP_LOG_NONE);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t *netif = esp_netif_new(&netif_config);
    eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    phy_config.autonego_timeout_ms = 100;
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_config), esp_eth_phy_new_dp83848(&phy_config));
    esp_eth_handle_t eth;
    ESP_ERROR_CHECK(esp_eth_driver_install(&config, &eth));
    ESP_ERROR_CHECK(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_ip, NULL));
    s_status.state = EOS_WIFI_IDLE;
    strcpy(s_status.ap_ssid, "EspOS-QEMU");
    if (eos_config_get("wifi_ssid", s_status.ssid, sizeof(s_status.ssid)) == ESP_OK) s_status.state = EOS_WIFI_CONNECTED;
    return esp_eth_start(eth);
}

bool eos_wifi_chip(char *out, size_t size) { return false; }

void eos_wifi_status(eos_wifi_status_t *out)
{
    *out = s_status;
    if (out->state == EOS_WIFI_CONNECTED) out->rssi = -62;
}

esp_err_t eos_wifi_scan(eos_wifi_network_t *out, uint16_t *count)
{
    static const eos_wifi_network_t fake[] = {
        { "Maison \"5G\" <b>", -48, 6, true },
        { "Invités", -71, 11, false },
    };
    if (*count > 2) *count = 2;
    memcpy(out, fake, *count * sizeof(*fake));
    return ESP_OK;
}

esp_err_t eos_wifi_connect(const char *ssid, const char *password)
{
    if (!ssid[0] || strlen(ssid) > 32) return ESP_ERR_INVALID_ARG;
    if (strlen(password) > 64 || (password[0] && strlen(password) < 8)) return ESP_ERR_INVALID_ARG;
    strcpy(s_status.ssid, ssid);
    s_status.state = EOS_WIFI_CONNECTED;
    esp_err_t err = eos_config_set("wifi_ssid", ssid);
    return err == ESP_OK ? eos_config_set("wifi_pass", password) : err;
}

esp_err_t eos_wifi_forget(void)
{
    s_status.ssid[0] = '\0';
    s_status.state = EOS_WIFI_IDLE;
    return eos_config_erase("wifi_ssid");
}
