#include "eos_ui_priv.h"
#include "eos.h"
#include "eos_display.h"
#include "eos_net.h"
#include "eos_term.h"
#include "eos_wifi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* ---- Terminal ---- */

static lv_obj_t *s_keys;        /* the on-screen keyboard. Only valid while the terminal is shown. */

static void fit_terminal(lv_obj_t *terminal)
{
    const bool typing = s_keys && !lv_obj_is_hidden(s_keys);
    lv_obj_set_height(terminal, lv_obj_get_content_height(lv_obj_get_parent(terminal)) - (typing ? eos_ui_layout()->keyboard_height : 0));
    lv_obj_update_layout(terminal);
}

/* Dragging the text scrolls it, and a touch shows or hides the keyboard */
static void terminal_touched(lv_event_t *event)
{
    static int moved, total;
    lv_obj_t *terminal = lv_event_get_current_target(event);
    if (lv_event_get_code(event) == LV_EVENT_PRESSED) {
        moved = total = 0;
    } else if (lv_event_get_code(event) == LV_EVENT_PRESSING) {
        lv_point_t step;
        lv_indev_get_vect(lv_indev_active(), &step);
        moved += step.y;
        total += LV_ABS(step.y);
        const int lines = moved / EOS_TERM_LINE_HEIGHT;
        if (lines) eos_term_scroll(lines);
        moved -= lines * EOS_TERM_LINE_HEIGHT;
    } else if (total < EOS_TERM_LINE_HEIGHT) {
        lv_obj_set_hidden(s_keys, !lv_obj_is_hidden(s_keys));
        fit_terminal(terminal);
    }
}

static void build_terminal(lv_obj_t *content)
{
    lv_obj_t *terminal = eos_term_create(content);
    s_keys = NULL;
    if (!eos_ui_touch()) return;
    s_keys = eos_ui_keyboard(content, 0, NULL, eos_term_shell_key);
    lv_obj_update_layout(content);
    lv_obj_set_scrollable(content, false);
    lv_obj_add_event_cb(terminal, terminal_touched, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(terminal, terminal_touched, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(terminal, terminal_touched, LV_EVENT_CLICKED, NULL);
    fit_terminal(terminal);
}

static bool terminal_key(eos_key_t key)
{
    switch (key) {
        case EOS_KEY_START: case EOS_KEY_SELECT: return false;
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

void eos_ui_terminal(void)
{
    static const eos_screen_t screen = {
        .build = build_terminal, .key = terminal_key, .back = eos_ui_home,
    };
    eos_ui_show(&screen);
    if (eos_term_shell_start() != ESP_OK) {
        static const char error[] = "Pas assez de mémoire pour le terminal.\n";
        eos_term_write(error, sizeof(error) - 1);
    }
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
    lv_obj_t *list = eos_ui_list(content);
    char text[96];
    snprintf(text, sizeof(text), "Mot de passe de « %s »", s_chosen);
    s_wifi_state = eos_ui_text(list, text);
    lv_obj_t *field = eos_ui_text_field(list, "", join);
    lv_obj_set_width(field, lv_pct(100));
}

static void choose_network(lv_event_t *event)
{
    static const eos_screen_t screen = {
        .title = "WiFi", .build = build_password, .back = eos_ui_wifi,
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
    s_wifi_list = eos_ui_list(content);
    s_wifi_state = eos_ui_text(s_wifi_list, "");
    lv_obj_add_event_cb(s_wifi_state, wifi_deleted, LV_EVENT_DELETE, NULL);
    eos_ui_button(s_wifi_list, LV_SYMBOL_REFRESH, s_scan == SCAN_RUNNING ? "Recherche..." : "Chercher", NULL, start_scan, NULL);
    if (s_scan == SCAN_DONE) {
        for (int i = 0; i < s_network_count; i++) {
            char text[32];
            snprintf(text, sizeof(text), "%s, %d dBm", s_networks[i].secured ? "Sécurisé" : "Ouvert", s_networks[i].rssi);
            lv_obj_t *button = eos_ui_button(s_wifi_list, LV_SYMBOL_WIFI, s_networks[i].ssid, text, choose_network, (void *)(intptr_t)i);
            if (i == 0) lv_group_focus_obj(button);
        }
        if (s_network_count == 0) eos_ui_text(s_wifi_list, "Aucun réseau trouvé.");
    }
    if (s_scan == SCAN_FAILED) eos_ui_text(s_wifi_list, "La recherche a échoué. Réessaie dans quelques secondes.");
    if (wifi.ssid[0]) eos_ui_button(s_wifi_list, LV_SYMBOL_TRASH, "Oublier ce réseau", NULL, forget, NULL);
    refresh_wifi();
}

static const eos_screen_t s_wifi_screen = {
    .title = "WiFi", .build = build_wifi, .refresh = refresh_wifi, .back = eos_ui_home,
};

void eos_ui_wifi(void) { eos_ui_show(&s_wifi_screen); }

/* ---- About the board ---- */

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
    if (eos_ui_layout()->level == EOS_UI_SMALL) {
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_width(right, lv_pct(100));
    } else {
        lv_obj_set_x(right, 105);
    }
}

static void build_info(lv_obj_t *content)
{
    static const char *const faces[] = { "aucune", "clavier", "calculatrice", "gamepad" };
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(content, 14, 0);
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

static void show_info(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = "À propos de la carte", .build = build_info, .back = eos_ui_settings };
    eos_ui_show(&screen);
}

/* ---- Settings ---- */

static lv_obj_t *s_name_message;

static void save_name(const char *name)
{
    if (eos_net_set_hostname(name) == ESP_OK) eos_ui_settings();
    else lv_label_set_text(s_name_message, "De 1 à 32 lettres sans accent, chiffres ou tirets.");
}

static void build_name(lv_obj_t *content)
{
    lv_obj_t *list = eos_ui_list(content);
    s_name_message = eos_ui_text(list, "Nom de la carte sur le réseau, sans « .local »");
    eos_net_settings_t net;
    eos_net_get(&net);
    lv_obj_t *field = eos_ui_text_field(list, "", save_name);
    lv_obj_set_width(field, lv_pct(100));
    lv_textarea_set_text(field, net.hostname);
}

static void show_name(lv_event_t *event)
{
    static const eos_screen_t screen = { .title = "Nom de la carte", .build = build_name, .back = eos_ui_settings };
    eos_ui_show(&screen);
}

static void change_brightness(lv_event_t *event)
{
    char text[16];
    snprintf(text, sizeof(text), "%d %%", eos_ui_next_brightness());
    eos_ui_button_set_detail(lv_event_get_current_target(event), text);
}

static void open_wifi(lv_event_t *event) { eos_ui_wifi(); }

static void open_bluetooth(lv_event_t *event) { eos_ui_bluetooth(); }

static void open_theme(lv_event_t *event) { eos_ui_theme(); }

static void build_settings(lv_obj_t *content)
{
    char text[64];
    lv_obj_t *list = eos_ui_list(content);
    eos_ui_wifi_summary(text, sizeof(text));
    eos_ui_button(list, LV_SYMBOL_WIFI, "WiFi", text, open_wifi, NULL);
    if (eos_ui_bluetooth_summary(text, sizeof(text))) eos_ui_button(list, LV_SYMBOL_BLUETOOTH, "Bluetooth", text, open_bluetooth, NULL);
    snprintf(text, sizeof(text), "%d %%", eos_display_brightness());
    eos_ui_button(list, LV_SYMBOL_EYE_OPEN, "Luminosité", text, change_brightness, NULL);
    eos_ui_theme_summary(text, sizeof(text));
    eos_ui_button(list, LV_SYMBOL_TINT, "Couleurs", text, open_theme, NULL);
    eos_net_settings_t net;
    eos_net_get(&net);
    snprintf(text, sizeof(text), "%s.local", net.hostname);
    eos_ui_button(list, LV_SYMBOL_EDIT, "Nom de la carte", text, show_name, NULL);
    eos_ui_button(list, LV_SYMBOL_LIST, "À propos de la carte", "Mémoire, page web et mot de passe", show_info, NULL);
}

void eos_ui_settings(void)
{
    static const eos_screen_t screen = { .title = "Réglages", .build = build_settings, .back = eos_ui_home };
    eos_ui_show(&screen);
}
