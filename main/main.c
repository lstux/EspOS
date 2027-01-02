#include <stdio.h>
#include "eos.h"
#include "eos_apps.h"
#include "eos_bt.h"
#include "eos_input.h"
#include "eos_net.h"
#include "eos_shell.h"
#include "eos_update.h"
#include "eos_ui.h"
#include "eos_web.h"
#include "eos_wifi.h"
#include "sdkconfig.h"

/* A service that fails is reported and skipped, so that the shell stays available for repairs */
static void start(const char *name, esp_err_t err)
{
    if (err != ESP_OK) printf("%s failed: %s\n", name, esp_err_to_name(err));
}

/* Says on the display what comes next, on the boards that have one */
#if CONFIG_EOS_DISPLAY
#define BOOT(step) eos_ui_boot(step)
#else
#define BOOT(step) ((void)0)
#endif

void app_main(void)
{
    start("Storage", eos_init());
#if CONFIG_EOS_UPDATE
    eos_update_boot();
#endif
    BOOT(EOS_BOOT_APPS);
    start("Apps", eos_apps_init());
    start("Keys", eos_input_start());
    BOOT(EOS_BOOT_WIFI);
    start("WiFi", eos_wifi_start());
    BOOT(EOS_BOOT_SERVICES);
    start("Network name and time", eos_net_start());
    start("Web", eos_web_start());

    char password[EOS_WIFI_PASSWORD_SIZE];
    if (eos_password_get(password, sizeof(password)) == ESP_OK) {
        eos_wifi_status_t wifi;
        eos_wifi_status(&wifi);
        printf("\nWeb user 'admin', password '%s'\n", password);
        if (wifi.ap_active) printf("Join the WiFi '%s' with the same password, then open http://%s\n", wifi.ap_ssid, wifi.ap_ip);
    }
    start("Shell", eos_shell_start());
#if CONFIG_EOS_DISPLAY
    BOOT(EOS_BOOT_INTERFACE);
    start("Display", eos_ui_start());
    eos_ui_boot_end();          /* if the interface failed */
#endif
#if CONFIG_EOS_UPDATE
    eos_update_started();       /* up to here: this version works */
#endif
    /* Last: on some boards it waits seconds for the radio, and the rest needn't wait with it */
    start("Bluetooth", eos_bt_start());
}
