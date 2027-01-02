#include "eos_commands.h"
#include "breezy_cmd.h"
#include "eos.h"
#include "eos_board.h"
#include "eos_bt.h"
#include "eos_apps.h"
#include "eos_input.h"
#include "eos_wifi.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "esp_console.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#define KB(bytes) ((unsigned)((bytes) / 1024))

static int cmd_echo(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) printf("%s%s", argv[i], i < argc - 1 ? " " : "");
    printf("\n");
    return 0;
}

static int cmd_pwd(int argc, char **argv)
{
    printf("%s\n", eos_path_cwd());
    return 0;
}

static int cmd_cd(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "/data";
    if (chdir(path) == 0) return 0;
    printf("cd: %s: %s\n", path, errno == ENOTDIR ? "not a directory" : "no such directory");
    return 1;
}

static int cmd_clear(int argc, char **argv)
{
    printf("\033[2J\033[H");
    return 0;
}

static int cmd_df(int argc, char **argv)
{
    const eos_mount_t *mounts;
    size_t count = eos_fs_mounts(&mounts);
    printf("%-8s %-9s %10s %10s %10s\n", "Mount", "Type", "Size KB", "Used KB", "Free KB");
    for (size_t i = 0; i < count; i++) {
        uint64_t total, used;
        if (!mounts[i].mounted || eos_fs_usage(mounts[i].path, &total, &used) != ESP_OK) continue;
        printf("%-8s %-9s %10u %10u %10u\n", mounts[i].path, mounts[i].type, KB(total), KB(used), KB(total - used));
    }
    return 0;
}

static int cmd_info(int argc, char **argv)
{
    eos_info_t i;
    eos_info(&i);
    printf("EspOS     %s\n", eos_version());
    printf("Board     %s\n", i.board);
    printf("Chip      %s rev %u.%u, %u cores\n", i.chip, i.chip_revision / 100, i.chip_revision % 100, i.cores);
    printf("Flash     %u MB\n", (unsigned)(i.flash_size / (1024 * 1024)));
    printf("RAM       %u KB free, %u KB at the lowest\n", KB(i.ram_free), KB(i.ram_min_free));
    char radio[32];
    if (eos_wifi_chip(radio, sizeof(radio))) printf("WiFi chip %s\n", radio);
    printf("App code  %u KB free, largest block %u KB\n", KB(i.exec_free), KB(i.exec_largest));
    eos_battery_t battery;
    if (eos_battery(&battery)) {
        if (battery.percent < 0) printf("Battery   on USB power, level unknown");
        else printf("Battery   %d%%%s", battery.percent, battery.charging ? ", charging" : "");
        if (battery.mv) printf(", %d mV", battery.mv);
        printf("\n");
    }
    printf("MAC       %02x:%02x:%02x:%02x:%02x:%02x\n", i.mac[0], i.mac[1], i.mac[2], i.mac[3], i.mac[4], i.mac[5]);
    printf("Uptime    %u s\n", (unsigned)i.uptime_s);
    return 0;
}

static int cmd_reboot(int argc, char **argv)
{
    fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}

static int cmd_poweroff(int argc, char **argv)
{
    fflush(stdout);
    eos_fs_sd_unmount();
    eos_board_power_off();
    return 0;
}

static int cmd_sd(int argc, char **argv)
{
    esp_err_t err;
    if (argc == 2 && strcmp(argv[1], "mount") == 0) {
        err = eos_fs_sd_mount();
    } else if (argc == 2 && strcmp(argv[1], "unmount") == 0) {
        if (strncmp(eos_path_cwd(), "/sd", 3) == 0) chdir("/data");
        err = eos_fs_sd_unmount();
    } else {
        printf("usage: sd mount|unmount\n");
        return 2;
    }
    if (err == ESP_OK) return 0;
    printf("sd: %s\n", err == ESP_ERR_NOT_SUPPORTED ? "this board has no SD card slot"
                     : err == ESP_ERR_INVALID_STATE ? "not mounted"
                     : "no card, or not a FAT32 card");
    return 1;
}

/* ---- wifi ---- */

static int wifi_scan(void)
{
    uint16_t count = 20;
    eos_wifi_network_t *networks = calloc(count, sizeof(*networks));
    if (!networks) return 1;
    esp_err_t err = eos_wifi_scan(networks, &count);
    if (err != ESP_OK) printf("wifi: scan failed (%s), try again in a few seconds\n", esp_err_to_name(err));
    for (uint16_t i = 0; err == ESP_OK && i < count; i++) {
        printf("%4d dBm  ch %2u  %-6s  %s\n", networks[i].rssi, networks[i].channel, networks[i].secured ? "locked" : "open", networks[i].ssid);
    }
    free(networks);
    return err == ESP_OK ? 0 : 1;
}

static int wifi_status(void)
{
    static const char *const states[] = { "off", "no saved network", "connecting", "connected" };
    eos_wifi_status_t s;
    eos_wifi_status(&s);
    printf("State   %s\n", states[s.state]);
    if (s.ssid[0]) printf("SSID    %s\n", s.ssid);
    if (s.ip[0]) printf("IP      %s\n", s.ip);
    if (s.state == EOS_WIFI_CONNECTED) printf("Signal  %d dBm\n", s.rssi);
    if (s.last_error) printf("Error   reason %u\n", s.last_error);
    if (s.ap_active) printf("Own AP  %s, http://%s\n", s.ap_ssid, s.ap_ip);
    return 0;
}

static int wifi_connect(const char *ssid, const char *password)
{
    esp_err_t err = eos_wifi_connect(ssid, password);
    if (err != ESP_OK) {
        printf("wifi: %s\n", err == ESP_ERR_INVALID_ARG ? "the name has 1 to 32 characters, the password 8 to 64 (or none)" : esp_err_to_name(err));
        return 1;
    }
    printf("Saved. Connecting to %s", ssid);
    for (int i = 0; i < 30; i++) {
        eos_wifi_status_t s;
        eos_wifi_status(&s);
        if (s.state == EOS_WIFI_CONNECTED) {
            printf("\nConnected, IP %s\n", s.ip);
            return 0;
        }
        printf(".");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    printf("\nNot connected yet: check the password. EspOS keeps trying, see 'wifi status'.\n");
    return 1;
}

static int cmd_wifi(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "status";
    if (strcmp(action, "status") == 0) return wifi_status();
    if (strcmp(action, "scan") == 0) return wifi_scan();
    if (strcmp(action, "connect") == 0 && (argc == 3 || argc == 4)) return wifi_connect(argv[2], argc == 4 ? argv[3] : "");
    if (strcmp(action, "forget") == 0) return eos_wifi_forget() == ESP_OK ? 0 : 1;
    printf("usage: wifi [status|scan|connect <ssid> [password]|forget]\n");
    return 2;
}

static int cmd_passwd(int argc, char **argv)
{
    char password[EOS_WIFI_PASSWORD_SIZE];
    if (argc == 1) {
        if (eos_password_get(password, sizeof(password)) != ESP_OK) return 1;
        printf("Web user 'admin', password '%s' (also for the board's own WiFi)\n", password);
        return 0;
    }
    if (argc != 2 || eos_password_set(argv[1]) != ESP_OK) {
        printf("usage: passwd [new password: 8 to 63 ASCII characters]\n");
        return 2;
    }
    printf("Password changed. The board's own WiFi uses it after a reboot.\n");
    return 0;
}

/* ---- bt ---- */

static eos_bt_device_t *s_bt_found;
static size_t s_bt_found_count;

static const char *bt_kind(uint8_t kinds)
{
    if (kinds & EOS_BT_GAMEPAD) return "gamepad";
    if (kinds & EOS_BT_KEYBOARD) return "keyboard";
    return kinds & EOS_BT_MOUSE ? "mouse" : "?";
}

static int bt_status(void)
{
    eos_bt_status_t s;
    eos_bt_status(&s);
    if (!s.supported) {
        printf("This firmware has no Bluetooth\n");
        return 1;
    }
    printf("State   %s%s\n", s.running ? "on" : "off", s.enabled == s.running ? "" : s.enabled ? ", on after a restart" : ", off after a restart");
    printf("Layout  %s\n", eos_bt_layout());
    eos_bt_device_t devices[EOS_BT_MAX_SAVED];
    const size_t count = eos_bt_saved(devices);
    for (size_t i = 0; i < count; i++) {
        printf("%u  %-8s  %-13s  %s", (unsigned)i + 1, bt_kind(devices[i].kinds), devices[i].connected ? "connected" : "not connected", devices[i].name);
        if (devices[i].battery >= 0) printf("  battery %d%%", devices[i].battery);
        printf("\n");
    }
    return 0;
}

static int bt_scan(void)
{
    s_bt_found_count = 12;
    if (!s_bt_found) s_bt_found = calloc(s_bt_found_count, sizeof(*s_bt_found));
    printf("Searching. Put the device in pairing mode.\n");
    fflush(stdout);
    esp_err_t err = s_bt_found ? eos_bt_scan(s_bt_found, &s_bt_found_count) : ESP_ERR_NO_MEM;
    if (err != ESP_OK) {
        s_bt_found_count = 0;
        printf("bt: %s\n", err == ESP_ERR_INVALID_STATE ? "Bluetooth is off or busy, see 'bt'" : esp_err_to_name(err));
        return 1;
    }
    for (size_t i = 0; i < s_bt_found_count; i++) {
        printf("%2u  %4d dBm  %-8s  %s\n", (unsigned)i + 1, s_bt_found[i].rssi, bt_kind(s_bt_found[i].kinds), s_bt_found[i].name[0] ? s_bt_found[i].name : "(no name)");
    }
    if (s_bt_found_count) printf("Then: bt connect <number>\n");
    else printf("Nothing found\n");
    return 0;
}

static int bt_connect(const eos_bt_device_t *device)
{
    static const char *const errors[] = { "", "no answer", "pairing failed", "not a keyboard, a mouse or a gamepad" };
    esp_err_t err = eos_bt_connect(device);
    if (err != ESP_OK) {
        printf("bt: %s\n", err == ESP_ERR_NO_MEM ? "too many devices, forget one first" : esp_err_to_name(err));
        return 1;
    }
    uint32_t shown = 0;
    eos_bt_status_t s;
    do {
        vTaskDelay(pdMS_TO_TICKS(200));
        eos_bt_status(&s);
        if (s.passkey && s.passkey != shown) printf("Type %06u on the keyboard, then Enter\n", (unsigned)s.passkey);
        shown = s.passkey;
        fflush(stdout);
    } while (s.connecting);
    printf("%s\n", s.error ? errors[s.error] : "Connected");
    return s.error ? 1 : 0;
}

static int bt_simulate(int argc, char **argv)
{
    uint8_t data[16];
    size_t size = 0;
    for (int i = 4; i < argc && size < sizeof(data); i++) data[size++] = strtol(argv[i], NULL, 16);
    esp_err_t err = eos_bt_simulate(atoi(argv[2]), atoi(argv[3]), data, size);
    if (err != ESP_OK) printf("bt: %s\n", err == ESP_ERR_NOT_SUPPORTED ? "only in the emulator" : "not connected");
    return err == ESP_OK ? 0 : 1;
}

static int cmd_bt(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "status";
    const int number = argc == 3 ? atoi(argv[2]) : 0;
    if (strcmp(action, "status") == 0) return bt_status();
    if (strcmp(action, "scan") == 0) return bt_scan();
    if (strcmp(action, "on") == 0 || strcmp(action, "off") == 0) {
        if (eos_bt_enable(action[1] == 'n') != ESP_OK) return bt_status();
        printf("Saved. Restart the board to apply it: reboot\n");
        return 0;
    }
    if (strcmp(action, "connect") == 0 && number > 0) {
        if (number <= s_bt_found_count) return bt_connect(&s_bt_found[number - 1]);
        printf("bt: search first, with 'bt scan'\n");
        return 1;
    }
    if (strcmp(action, "forget") == 0 && number > 0) {
        eos_bt_device_t devices[EOS_BT_MAX_SAVED];
        if (number <= eos_bt_saved(devices)) return eos_bt_forget(&devices[number - 1].address) == ESP_OK ? 0 : 1;
        printf("bt: no such device\n");
        return 1;
    }
    if (strcmp(action, "layout") == 0 && argc == 3 && eos_bt_set_layout(argv[2]) == ESP_OK) return 0;
    if (strcmp(action, "report") == 0 && argc > 4) return bt_simulate(argc, argv);
    printf("usage: bt [status]                 the saved devices\n"
           "       bt on|off                   from the next restart\n"
           "       bt scan                     look for keyboards, mice and gamepads\n"
           "       bt connect <number>         pair with one that was found\n"
           "       bt forget <number>          of the list of 'bt'\n"
           "       bt layout azerty|qwerty     the letters printed on the keyboard\n");
    return 2;
}

/* ---- keys ---- */

static const char *const s_faces[] = { "auto", "keyboard", "calculator", "gamepad" };

static void print_key(eos_key_t key)
{
    const char *name = eos_key_name(key);
    if (key == EOS_KEY_NONE) printf("nothing");
    else if (name) printf("%s", name);
    else if (key < 0x80) printf("%c", key);
    else printf("%c%c", 0xC0 | key >> 6, 0x80 | (key & 0x3F));      /* Latin-1 in UTF-8 */
}

static QueueHandle_t s_codes;
typedef struct { uint8_t code; eos_key_t key; } pressed_t;

static void on_face_code(uint8_t code, eos_key_t key)
{
    const pressed_t pressed = { code, key };
    xQueueSend(s_codes, &pressed, 0);
}

static int keys_test(void)
{
    if (!s_codes) s_codes = xQueueCreate(16, sizeof(pressed_t));
    if (!s_codes) return 1;
    xQueueReset(s_codes);
    printf("Press the keys of the face. Ends after 10 seconds without a key.\n");
    fflush(stdout);
    eos_face_monitor(on_face_code);
    pressed_t pressed;
    while (xQueueReceive(s_codes, &pressed, pdMS_TO_TICKS(10000)) == pdTRUE) {
        printf("0x%02x  ", pressed.code);
        print_key(pressed.key);
        printf("\n");
        fflush(stdout);
    }
    eos_face_monitor(NULL);
    return 0;
}

static int keys_status(void)
{
    const eos_face_t type = eos_face_type();
    printf("Face    %s%s\n", type == EOS_FACE_NONE ? "none" : s_faces[type], eos_face_selected() == EOS_FACE_AUTO ? "" : " (forced)");
    printf("Layout  %s\n", eos_keymap_layout());
    uint8_t code;
    eos_key_t key;
    for (size_t i = 0; eos_keymap_get(i, &code, &key); i++) {
        printf("Change  0x%02x  ", code);
        print_key(key);
        printf("\n");
    }
    return 0;
}

/* Sends "up", "ok"... as that key, and any other text letter by letter */
static void keys_send(const char *text)
{
    eos_key_t key = eos_key_parse(text);
    if (key != EOS_KEY_NONE) {
        eos_key_send(key);
        return;
    }
    while (*text) {
        char one[3] = { text[0], (text[0] & 0x80) ? text[1] : '\0' };
        eos_key_send(eos_key_parse(one));
        text += strlen(one);
        vTaskDelay(pdMS_TO_TICKS(20));      /* the queue is short */
    }
}

static int cmd_touch(int argc, char **argv)
{
    int values[5];
    bool valid = argc == 1 || argc == 3 || argc == 4 || argc == 5 || argc == 6;
    for (int i = 1; valid && i < argc; i++) {
        char *end;
        values[i - 1] = strtol(argv[i], &end, 10);
        valid = !*end && values[i - 1] >= 0 && values[i - 1] < 10000;
    }
    if (!valid) {
        printf("usage: touch                            show the touches for 10 seconds\n"
               "       touch <x> <y> [<ms>]             as if a finger touched the screen\n"
               "       touch <x> <y> <x2> <y2> [<ms>]   as if it moved\n");
        return 2;
    }
    if (!eos_board()->touch) {
        printf("touch: no touch screen\n");
        return 1;
    }
    if (argc == 1) {
        printf("Touch the screen.\n");
        for (int i = 0; i < 100; i++) {
            int x, y;
            if (eos_touch_read(&x, &y)) printf("%d %d\n", x, y);
            fflush(stdout);
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    } else if (argc <= 4) {
        eos_touch_simulate(values[0], values[1], values[0], values[1], argc == 4 ? values[2] : 80);
    } else {
        eos_touch_simulate(values[0], values[1], values[2], values[3], argc == 6 ? values[4] : 200);
    }
    return 0;
}

static int cmd_keys(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "status";
    esp_err_t err = ESP_ERR_INVALID_ARG;
    if (strcmp(action, "status") == 0) return keys_status();
    if (strcmp(action, "test") == 0) return keys_test();
    if (strcmp(action, "layout") == 0 && argc == 3) err = eos_keymap_set_layout(argv[2]);
    if (strcmp(action, "reset") == 0) err = eos_keymap_reset();
    if (strcmp(action, "face") == 0 && argc == 3) {
        for (int i = 0; i < 4; i++) {
            if (strcmp(argv[2], s_faces[i]) == 0) err = eos_face_select(i);
        }
    }
    if (strcmp(action, "map") == 0 && (argc == 3 || argc == 4)) {
        char *end;
        long code = strtol(argv[2], &end, 0);
        eos_key_t key = argc == 4 ? eos_key_parse(argv[3]) : EOS_KEY_NONE;
        if (!*end && code > 0 && code < 256 && (argc == 3 || key != EOS_KEY_NONE)) err = eos_keymap_set(code, key);
    }
    if (strcmp(action, "send") == 0 && argc >= 3) {
        for (int i = 2; i < argc; i++) keys_send(argv[i]);
        return 0;
    }
    if (strcmp(action, "code") == 0 && argc >= 3) {
        for (int i = 2; i < argc; i++) eos_face_feed(strtol(argv[i], NULL, 0));
        return 0;
    }
    if (err == ESP_OK) return 0;
    if (err != ESP_ERR_INVALID_ARG) {
        printf("keys: %s\n", err == ESP_ERR_NO_MEM ? "too many changes" : esp_err_to_name(err));
        return 1;
    }
    printf("usage: keys [status]\n"
           "       keys test                    show the codes of the face\n"
           "       keys layout qwerty|azerty    the letters printed on the keyboard\n"
           "       keys map <code> [<key>]      change a key, e.g. keys map 0x24 up. Without a key: undo\n"
           "       keys reset                   undo all the changes\n"
           "       keys face auto|keyboard|calculator|gamepad\n"
           "       keys send <key or text>...   as if it was pressed\n"
           "       keys code <code>...          as if the face sent it\n");
    return 2;
}

/* ---- app ---- */

static void print_app(const char *path, bool standalone, void *ctx)
{
    printf("%-10s  %s\n", standalone ? "standalone" : "module", path);
}

/* eos_exec.c handles "app run" itself */
static int cmd_app(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "list") == 0) {
        eos_apps_list(print_app, NULL);
        return 0;
    }
    printf("usage: app list | app run <file> [args]\n"
           "  .elf  module: runs inside EspOS\n"
           "  .bin  standalone image: copied to flash, then the board restarts on it\n");
    return 2;
}

esp_err_t eos_commands_register(void)
{
    static const esp_console_cmd_t commands[] = {
        { .command = "ls", .help = "List a directory", .hint = "[path]", .func = cmd_ls },
        { .command = "cd", .help = "Change directory", .hint = "[path]", .func = cmd_cd },
        { .command = "pwd", .help = "Print the current directory", .func = cmd_pwd },
        { .command = "cat", .help = "Print files", .hint = "<file>...", .func = cmd_cat },
        { .command = "more", .help = "Print a file page by page", .hint = "<file>", .func = cmd_more },
        { .command = "head", .help = "Print the first lines", .hint = "[-n N] <file>", .func = cmd_head },
        { .command = "tail", .help = "Print the last lines", .hint = "[-n N] <file>", .func = cmd_tail },
        { .command = "wc", .help = "Count lines, words and bytes", .hint = "[-lwc] [file]", .func = cmd_wc },
        { .command = "cksum", .help = "Print a checksum", .hint = "[file]...", .func = cmd_cksum },
        { .command = "cp", .help = "Copy files", .hint = "<source>... <target>", .func = cmd_cp },
        { .command = "mv", .help = "Move or rename files", .hint = "<source>... <target>", .func = cmd_mv },
        { .command = "rm", .help = "Delete files", .hint = "[-rf] <file>...", .func = cmd_rm },
        { .command = "mkdir", .help = "Create directories", .hint = "[-p] <dir>...", .func = cmd_mkdir },
        { .command = "df", .help = "Show the free disk space", .func = cmd_df },
        { .command = "du", .help = "Show the size of a directory", .hint = "[-s] [path]", .func = cmd_du },
        { .command = "echo", .help = "Print text", .hint = "[text]...", .func = cmd_echo },
        { .command = "printf", .help = "Print formatted text", .hint = "<format> [arg]...", .func = cmd_printf },
        { .command = "date", .help = "Show or set the time", .hint = "[\"YYYY-MM-DD HH:MM:SS\"]", .func = cmd_date },
        { .command = "clear", .help = "Clear the screen", .func = cmd_clear },
        { .command = "info", .help = "Show the board, chip and memory", .func = cmd_info },
        { .command = "sd", .help = "Mount or unmount the SD card", .hint = "mount|unmount", .func = cmd_sd },
        { .command = "wifi", .help = "Configure WiFi", .hint = "[status|scan|connect|forget]", .func = cmd_wifi },
#if CONFIG_EOS_HTTP_CLIENT
        { .command = "wget", .help = "Download a file over http or https", .hint = "[-O file|-] <url>", .func = cmd_wget },
#endif
#if CONFIG_EOS_AUDIO
        { .command = "sound", .help = "Volume, test tone, MP3 and WAV files", .hint = "[status|volume|tone|play]", .func = cmd_sound },
#endif
#if CONFIG_EOS_UPDATE
        { .command = "update", .help = "Update EspOS over the network", .hint = "[check|install|url]", .func = cmd_update },
#endif
        { .command = "store", .help = "Install apps over the network", .hint = "[list|install|remove|url]", .func = cmd_store },
        { .command = "ping", .help = "Test that a host answers", .hint = "[-c count] [-W ms] <host>", .func = cmd_ping },
        { .command = "nmap", .help = "List the hosts of the local network", .hint = "[-p ports]", .func = cmd_nmap },
        { .command = "hostname", .help = "Show or change the name of the board on the network", .hint = "[name]", .func = cmd_hostname },
        { .command = "ntp", .help = "Set the server that gives the time", .hint = "[server|off]", .func = cmd_ntp },
        { .command = "timezone", .help = "Show or change the time zone", .hint = "[TZ value]", .func = cmd_timezone },
        { .command = "gpio", .help = "Read and drive the free pins", .hint = "[header|pin] [up|down|in|pwm|off]", .func = cmd_gpio },
        { .command = "passwd", .help = "Show or change the web password", .hint = "[new]", .func = cmd_passwd },
        { .command = "app", .help = "List or run apps", .hint = "list | run <file>", .func = cmd_app },
        { .command = "bt", .help = "Bluetooth keyboards, mice and gamepads", .hint = "[scan|connect|forget|layout|on|off]", .func = cmd_bt },
        { .command = "keys", .help = "Set up and test the keyboard, gamepad or calculator face", .hint = "[test|layout|map|reset|face|send|code]", .func = cmd_keys },
        { .command = "touch", .help = "Test the touch screen", .hint = "[x y [x2 y2] [ms]]", .func = cmd_touch },
        { .command = "reboot", .help = "Restart the board", .func = cmd_reboot },
    };
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        esp_err_t err = esp_console_cmd_register(&commands[i]);
        if (err != ESP_OK) return err;
    }
    if (eos_board_has_power_off()) {
        const esp_console_cmd_t poweroff = { .command = "poweroff", .help = "Switch the board off", .func = cmd_poweroff };
        esp_err_t err = esp_console_cmd_register(&poweroff);
        if (err != ESP_OK) return err;
    }
    return esp_console_register_help_command();
}
