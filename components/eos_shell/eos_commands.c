#include "eos_commands.h"
#include "breezy_cmd.h"
#include "eos.h"
#include "eos_apps.h"
#include "eos_exec.h"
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
#include "freertos/task.h"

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
    printf("App code  %u KB free, largest block %u KB\n", KB(i.exec_free), KB(i.exec_largest));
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

/* ---- app ---- */

static bool has_suffix(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcasecmp(s + a - b, suffix) == 0;
}

static void app_list_dir(const char *path)
{
    DIR *dir = opendir(path);
    if (!dir) return;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const bool elf = has_suffix(entry->d_name, ".elf");
        if (elf || has_suffix(entry->d_name, ".bin")) {
            printf("%-10s  %s/%s\n", elf ? "module" : "standalone", path, entry->d_name);
        }
    }
    closedir(dir);
}

static int app_run(int argc, char **argv)
{
    char path[EOS_PATH_MAX];
    if (!eos_apps_find(argv[0], path, sizeof(path))) {
        printf("app: %s: not found\n", argv[0]);
        return 127;
    }
    if (!has_suffix(path, ".bin")) return eos_exec_elf(path, argc, argv);
    esp_err_t err = eos_apps_run_image(path);
    printf("app: %s: %s\n", argv[0], err == ESP_ERR_INVALID_SIZE ? "too large for the app partition"
                                    : err == ESP_ERR_INVALID_ARG ? "not an image for this chip"
                                    : esp_err_to_name(err));
    return 126;
}

static int cmd_app(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "list") == 0) {
        app_list_dir("/data/bin");
        app_list_dir("/sd/bin");
        return 0;
    }
    if (argc >= 3 && strcmp(argv[1], "run") == 0) return app_run(argc - 2, argv + 2);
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
        { .command = "date", .help = "Show or set the time (UTC)", .hint = "[\"YYYY-MM-DD HH:MM:SS\"]", .func = cmd_date },
        { .command = "clear", .help = "Clear the screen", .func = cmd_clear },
        { .command = "info", .help = "Show the board, chip and memory", .func = cmd_info },
        { .command = "sd", .help = "Mount or unmount the SD card", .hint = "mount|unmount", .func = cmd_sd },
        { .command = "wifi", .help = "Configure WiFi", .hint = "[status|scan|connect|forget]", .func = cmd_wifi },
        { .command = "passwd", .help = "Show or change the web password", .hint = "[new]", .func = cmd_passwd },
        { .command = "app", .help = "List or run apps", .hint = "list | run <file>", .func = cmd_app },
        { .command = "reboot", .help = "Restart the board", .func = cmd_reboot },
    };
    for (size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
        esp_err_t err = esp_console_cmd_register(&commands[i]);
        if (err != ESP_OK) return err;
    }
    return esp_console_register_help_command();
}
