/* update: a new version of EspOS over the network (eos_update.h) */
#include "eos_commands.h"
#include "eos.h"
#include "eos_update.h"

#include <stdio.h>
#include <string.h>
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *reason(esp_err_t err)
{
    switch (err) {
        case ESP_ERR_NOT_FOUND: return "nothing published there for this board";
        case ESP_ERR_INVALID_CRC: return "what was received is not what was announced";
        case ESP_ERR_INVALID_SIZE: return "it doesn't fit";
        case ESP_FAIL: return "no answer, or connection lost";
        default: return esp_err_to_name(err);
    }
}

static void progress(int percent, void *context)
{
    if (percent % 10 == 0) printf("%d %%\n", percent);
}

int cmd_update(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "check";
    if (!strcmp(action, "url")) {
        char url[200];
        if (argc > 2 && eos_update_set_url(strcmp(argv[2], "default") ? argv[2] : "") != ESP_OK) {
            printf("update: an address that ends with /\n");
            return 1;
        }
        eos_update_url(url, sizeof(url));
        printf("%s\n", url);
        return 0;
    }
    /* "again" installs what is published even when it isn't newer */
    const bool installs = !strcmp(action, "install"), again = argc > 2 && !strcmp(argv[2], "again");
    if (argc > 3 || (strcmp(action, "check") && !installs) || (argc > 2 && !(installs && again))) {
        printf("usage: update [check]\n"
               "       update install [again]\n"
               "       update url [address|default]\n");
        return 2;
    }
    if (!eos_update_supported()) {
        printf("update: this board has no room for two versions, or was flashed before there was: flash it by USB\n");
        return 1;
    }
    eos_update_t update;
    esp_err_t err = eos_update_check(&update);
    if (err != ESP_OK) {
        printf("update: %s\n", reason(err));
        return 1;
    }
    printf("Running %s, published %s%s\n", eos_version(), update.version, update.newer ? "" : " (nothing newer)");
    if (!installs || (!update.newer && !again)) return 0;
    err = eos_update_install(&update, progress, NULL);
    if (err != ESP_OK) {
        printf("update: %s\n", reason(err));
        return 1;
    }
    printf("Restarting\n");
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}
