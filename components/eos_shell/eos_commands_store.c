/* store: the apps that can be installed over the network (eos_store.h) */
#include "eos_commands.h"
#include "eos_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *reason(esp_err_t err)
{
    switch (err) {
        case ESP_ERR_NOT_FOUND: return "no catalog there for this board";
        case ESP_ERR_NOT_SUPPORTED: return "its apps are for another version of EspOS: update the system";
        case ESP_ERR_INVALID_CRC: return "what was received is not what the catalog says";
        case ESP_FAIL: return "no answer, or connection lost";
        default: return esp_err_to_name(err);
    }
}

int cmd_store(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "list";
    if (!strcmp(action, "url")) {
        char url[200];
        if (argc > 2 && eos_store_set_url(strcmp(argv[2], "default") ? argv[2] : "") != ESP_OK) {
            printf("store: an address that ends with /\n");
            return 1;
        }
        eos_store_url(url, sizeof(url));
        printf("%s\n", url);
        return 0;
    }
    const bool installs = !strcmp(action, "install"), removes = !strcmp(action, "remove");
    if (argc > 3 || (strcmp(action, "list") && !installs && !removes) || ((installs || removes) && argc != 3)) {
        printf("usage: store [list]\n"
               "       store install <app>      or update it\n"
               "       store remove <app>\n"
               "       store url [address|default]\n");
        return 2;
    }
    eos_store_app_t *apps = malloc(EOS_STORE_MOST * sizeof(*apps));
    if (!apps) return 1;
    int count, result = 0;
    const esp_err_t err = eos_store_list(apps, &count);
    if (err != ESP_OK) {
        printf("store: %s\n", reason(err));
        result = 1;
    } else if (!installs && !removes) {
        static const char *const states[] = { "", "installed", "update" };
        for (int i = 0; i < count; i++) {
            printf("%-10s %4u KB  %-9s %s\n", apps[i].id, (unsigned)((apps[i].size + 1023) / 1024), states[eos_store_state(&apps[i], NULL)], apps[i].about);
        }
    } else {
        int i = 0;
        while (i < count && strcmp(apps[i].id, argv[2])) i++;
        if (i == count) {
            printf("store: no app of that name\n");
            result = 1;
        } else {
            const esp_err_t done = installs ? eos_store_install(&apps[i]) : eos_store_remove(&apps[i]);
            if (done == ESP_OK) printf("%s %s\n", apps[i].name, installs ? "installed" : "removed");
            else printf("store: %s\n", installs ? reason(done) : "not installed");
            result = done != ESP_OK;
        }
    }
    free(apps);
    return result;
}
