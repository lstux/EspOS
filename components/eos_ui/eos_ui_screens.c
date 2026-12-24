#include "eos_ui_priv.h"
#include "eos.h"
#include "eos_apps.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define HINTS_LIST { LV_SYMBOL_UP, "OK", LV_SYMBOL_DOWN }

static void show_terminal(void);
static void show_apps(void);
static void show_wifi(void);
static void show_info(void);

static lv_obj_t *create_list(lv_obj_t *content)
{
    lv_obj_t *list = lv_obj_create(content);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(list, 6, 0);
    return list;
}

static lv_obj_t *add_button(lv_obj_t *list, const char *icon, const char *text, lv_event_cb_t clicked, void *data)
{
    lv_obj_t *button = lv_button_create(list);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_hor(button, 10, 0);
    lv_obj_set_style_pad_ver(button, 8, 0);
    lv_obj_set_style_radius(button, 6, 0);
    lv_obj_set_style_bg_color(button, EOS_COLOR_ACCENT, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_text_color(button, lv_color_black(), LV_STATE_FOCUS_KEY);
    lv_obj_t *image = lv_label_create(button);
    lv_label_set_text(image, icon);
    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_x(label, 28);
    lv_label_set_text(label, text);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, data);
    return button;
}

static lv_obj_t *add_text(lv_obj_t *list, const char *text)
{
    lv_obj_t *label = lv_label_create(list);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_color(label, EOS_COLOR_MUTED, 0);
    lv_obj_set_style_pad_all(label, 6, 0);
    lv_label_set_text(label, text);
    return label;
}

/* ---- Home ---- */

static void open_screen(lv_event_t *event)
{
    void (*show)(void) = lv_event_get_user_data(event);
    show();
}

static void build_home(lv_obj_t *content)
{
    static const struct { const char *icon, *text; void (*show)(void); } items[] = {
        { LV_SYMBOL_KEYBOARD, "Terminal", show_terminal },
        { LV_SYMBOL_PLAY, "Apps", show_apps },
        { LV_SYMBOL_WIFI, "WiFi", show_wifi },
        { LV_SYMBOL_SETTINGS, "Carte", show_info },
    };
    lv_obj_t *list = create_list(content);
    for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
        lv_obj_t *button = add_button(list, items[i].icon, items[i].text, open_screen, items[i].show);
        lv_obj_set_style_pad_ver(button, 14, 0);
    }
}

void eos_ui_home(void)
{
    static const eos_screen_t screen = { .title = "EspOS", .hints = HINTS_LIST, .build = build_home };
    eos_ui_show(&screen);
}

/* ---- Terminal ---- */

static void build_terminal(lv_obj_t *content) { eos_term_create(content); }

static bool terminal_key(eos_key_t key)
{
    switch (key) {
        case EOS_KEY_START: return false;
        case EOS_KEY_BACK:
            if (!eos_term_shell_waits()) return false;
            eos_term_shell_key(key);        /* ends the command's input */
            return true;
        case EOS_KEY_PREV: case EOS_KEY_PAGE_UP: eos_term_scroll(5); return true;
        case EOS_KEY_PAGE_DOWN: eos_term_scroll(-5); return true;
        case EOS_KEY_NEXT:
            if (eos_term_shell_waits()) eos_term_shell_key(key);
            else eos_term_scroll(-5);
            return true;
        default: eos_term_shell_key(key); return true;
    }
}

static void show_terminal(void)
{
    static const eos_screen_t screen = {
        .title = "Terminal", .hints = { LV_SYMBOL_UP, "OK  (long : retour)", LV_SYMBOL_DOWN },
        .build = build_terminal, .key = terminal_key, .back = eos_ui_home,
    };
    eos_ui_show(&screen);
    if (eos_term_shell_start() != ESP_OK) {
        static const char error[] = "Pas assez de mémoire pour le terminal.\n";
        eos_term_write(error, sizeof(error) - 1);
    }
}

/* ---- Apps ---- */

static void run_app(lv_event_t *event)
{
    char command[EOS_PATH_MAX + 16];
    snprintf(command, sizeof(command), "app run \"%s\"", (const char *)lv_event_get_user_data(event));
    show_terminal();
    eos_term_shell_run(command);
}

static void free_path(lv_event_t *event) { free(lv_event_get_user_data(event)); }

static void add_app(const char *path, bool standalone, void *list)
{
    char *copy = strdup(path);
    if (!copy) return;
    char text[80];
    snprintf(text, sizeof(text), "%s%s", strrchr(path, '/') + 1, standalone ? "  (redémarre la carte)" : "");
    lv_obj_t *button = add_button(list, standalone ? LV_SYMBOL_REFRESH : LV_SYMBOL_PLAY, text, run_app, copy);
    lv_obj_add_event_cb(button, free_path, LV_EVENT_DELETE, copy);
}

static void build_apps(lv_obj_t *content)
{
    lv_obj_t *list = create_list(content);
    eos_apps_list(add_app, list);
    if (lv_obj_get_child_count(list) == 0) add_text(list, "Aucune app. Copie des fichiers .elf ou .bin dans /sd/bin ou /data/bin.");
}

static void show_apps(void)
{
    static const eos_screen_t screen = {
        .title = "Apps", .hints = { LV_SYMBOL_UP, "OK  (long : retour)", LV_SYMBOL_DOWN }, .build = build_apps, .back = eos_ui_home,
    };
    eos_ui_show(&screen);
}

/* ---- WiFi ---- */

#define MAX_NETWORKS 16

typedef enum { SCAN_IDLE, SCAN_RUNNING, SCAN_DONE, SCAN_FAILED } scan_state_t;

static volatile scan_state_t s_scan;
static eos_wifi_network_t *s_networks;
static uint16_t s_network_count;
static lv_obj_t *s_wifi_list, *s_wifi_state;
static char s_chosen[EOS_WIFI_SSID_SIZE];

static const eos_screen_t s_wifi_screen;

static void scan_task(void *arg)
{
    s_network_count = MAX_NETWORKS;
    s_scan = eos_wifi_scan(s_networks, &s_network_count) == ESP_OK ? SCAN_DONE : SCAN_FAILED;
    vTaskDelete(NULL);
}

static void start_scan(lv_event_t *event)
{
    if (s_scan == SCAN_RUNNING) return;
    if (!s_networks) s_networks = malloc(MAX_NETWORKS * sizeof(*s_networks));
    s_scan = SCAN_RUNNING;
    if (!s_networks || xTaskCreate(scan_task, "wifi_scan", 4096, NULL, 3, NULL) != pdPASS) s_scan = SCAN_FAILED;
    eos_ui_show(&s_wifi_screen);
}

static void join(const char *password)
{
    if (eos_wifi_connect(s_chosen, password) == ESP_OK) {
        s_scan = SCAN_IDLE;
        eos_ui_show(&s_wifi_screen);
        return;
    }
    if (s_wifi_state) lv_label_set_text(s_wifi_state, "Le mot de passe doit avoir au moins 8 caractères.");
}

static void build_password(lv_obj_t *content)
{
    lv_obj_t *list = create_list(content);
    char text[96];
    snprintf(text, sizeof(text), "Mot de passe de « %s »", s_chosen);
    s_wifi_state = add_text(list, text);
    lv_obj_t *field = eos_ui_text_field(list, "", join);
    lv_obj_set_width(field, lv_pct(100));
}

static void choose_network(lv_event_t *event)
{
    static const eos_screen_t screen = {
        .title = "WiFi", .hints = { LV_SYMBOL_LEFT, "OK  (long : retour)", LV_SYMBOL_RIGHT }, .build = build_password, .back = show_wifi,
    };
    const eos_wifi_network_t *network = &s_networks[(intptr_t)lv_event_get_user_data(event)];
    strlcpy(s_chosen, network->ssid, sizeof(s_chosen));
    if (network->secured) eos_ui_show(&screen);
    else join("");
}

static void forget(lv_event_t *event)
{
    eos_wifi_forget();
    eos_ui_show(&s_wifi_screen);
}

static void refresh_wifi(void)
{
    static scan_state_t shown;
    if (shown != s_scan) {
        shown = s_scan;
        if (shown == SCAN_DONE || shown == SCAN_FAILED) {
            eos_ui_show(&s_wifi_screen);
            return;
        }
    }
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    char text[160];
    if (wifi.state == EOS_WIFI_CONNECTED) snprintf(text, sizeof(text), "Connecté à « %s »\nAdresse : %s", wifi.ssid, wifi.ip);
    else if (wifi.state == EOS_WIFI_CONNECTING) snprintf(text, sizeof(text), "Connexion à « %s »%s", wifi.ssid, wifi.last_error ? " : échec, nouvel essai en cours" : "...");
    else snprintf(text, sizeof(text), "Aucun réseau enregistré");
    if (wifi.ap_active) {
        const size_t len = strlen(text);
        snprintf(text + len, sizeof(text) - len, "\nRéseau de la carte : %s", wifi.ap_ssid);
    }
    if (strcmp(lv_label_get_text(s_wifi_state), text) != 0) lv_label_set_text(s_wifi_state, text);
}

static void wifi_deleted(lv_event_t *event)
{
    if (lv_event_get_target(event) == s_wifi_state) s_wifi_state = NULL;
}

static void build_wifi(lv_obj_t *content)
{
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    s_wifi_list = create_list(content);
    s_wifi_state = add_text(s_wifi_list, "");
    lv_obj_add_event_cb(s_wifi_state, wifi_deleted, LV_EVENT_DELETE, NULL);
    add_button(s_wifi_list, LV_SYMBOL_REFRESH, s_scan == SCAN_RUNNING ? "Recherche en cours..." : "Chercher les réseaux", start_scan, NULL);
    if (s_scan == SCAN_DONE) {
        for (int i = 0; i < s_network_count; i++) {
            char text[80];
            snprintf(text, sizeof(text), "%s  %d dBm%s", s_networks[i].ssid, s_networks[i].rssi, s_networks[i].secured ? "" : "  (ouvert)");
            lv_obj_t *button = add_button(s_wifi_list, LV_SYMBOL_WIFI, text, choose_network, (void *)(intptr_t)i);
            if (i == 0) lv_group_focus_obj(button);
        }
        if (s_network_count == 0) add_text(s_wifi_list, "Aucun réseau trouvé.");
    }
    if (s_scan == SCAN_FAILED) add_text(s_wifi_list, "La recherche a échoué. Réessaie dans quelques secondes.");
    if (wifi.ssid[0]) add_button(s_wifi_list, LV_SYMBOL_TRASH, "Oublier ce réseau", forget, NULL);
    refresh_wifi();
}

static const eos_screen_t s_wifi_screen = {
    .title = "WiFi", .hints = { LV_SYMBOL_UP, "OK  (long : retour)", LV_SYMBOL_DOWN },
    .build = build_wifi, .refresh = refresh_wifi, .back = eos_ui_home,
};

static void show_wifi(void) { eos_ui_show(&s_wifi_screen); }

/* ---- Board ---- */

static void add_row(lv_obj_t *list, const char *name, const char *format, ...)
{
    char value[96];
    va_list args;
    va_start(args, format);
    vsnprintf(value, sizeof(value), format, args);
    va_end(args);
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_ver(row, 3, 0);
    lv_obj_t *left = lv_label_create(row);
    lv_label_set_text(left, name);
    lv_obj_set_style_text_color(left, EOS_COLOR_MUTED, 0);
    lv_obj_t *right = lv_label_create(row);
    lv_label_set_text(right, value);
    lv_obj_set_x(right, 105);
}

static void build_info(lv_obj_t *content)
{
    static const char *const faces[] = { "aucune", "clavier", "calculatrice", "gamepad" };
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(content, 8, 0);
    eos_info_t info;
    eos_info(&info);
    eos_wifi_status_t wifi;
    eos_wifi_status(&wifi);
    char password[EOS_WIFI_PASSWORD_SIZE] = "";
    eos_password_get(password, sizeof(password));
    add_row(content, "Carte", "%s", info.board);
    add_row(content, "EspOS", "%s", eos_version());
    add_row(content, "Puce", "%s, rév. %d.%d", info.chip, info.chip_revision / 100, info.chip_revision % 100);
    add_row(content, "Flash", "%u Mo", (unsigned)(info.flash_size >> 20));
    if (info.psram_size) add_row(content, "PSRAM", "%u Mo", (unsigned)(info.psram_size >> 20));
    add_row(content, "RAM libre", "%u Ko", (unsigned)(info.ram_free >> 10));
    add_row(content, "Code d'app", "%u Ko au plus", (unsigned)(info.exec_largest >> 10));
    add_row(content, "Face", "%s", faces[eos_face_type()]);
    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    for (size_t i = 0; i < count; i++) {
        uint64_t total, used;
        if (!mounts[i].mounted || eos_fs_usage(mounts[i].path, &total, &used) != ESP_OK) continue;
        add_row(content, mounts[i].path, "%u Mo libres sur %u", (unsigned)((total - used) >> 20), (unsigned)(total >> 20));
    }
    if (wifi.state == EOS_WIFI_CONNECTED) add_row(content, "Page web", "http://%s", wifi.ip);
    if (wifi.ap_active) add_row(content, "Réseau", "%s", wifi.ap_ssid);
    if (wifi.ap_active) add_row(content, "Page web", "http://%s", wifi.ap_ip);
    add_row(content, "Compte", "admin");
    add_row(content, "Mot de passe", "%s", password);
}

static void show_info(void)
{
    static const eos_screen_t screen = {
        .title = "Carte", .hints = { LV_SYMBOL_UP, "(long : retour)", LV_SYMBOL_DOWN }, .build = build_info, .back = eos_ui_home,
    };
    eos_ui_show(&screen);
}
