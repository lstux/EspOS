#include "eos_shell.h"
#include "eos.h"
#include "eos_commands.h"
#include "eos_exec.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linenoise/linenoise.h"
#include "sdkconfig.h"
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#else
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#endif

#define LINE_MAX_LENGTH 256
#define CTRL_C 0x03
#define ESCAPE 0x1B

static TaskHandle_t s_shell;

static TaskHandle_t s_other_shell;
static bool (*s_other_stop)(void);

void eos_shell_on_stop(TaskHandle_t shell, bool (*wants_stop)(void))
{
    s_other_stop = wants_stop;
    s_other_shell = shell;
}

bool eos_shell_wants_stop(void)
{
    if (s_other_shell && xTaskGetCurrentTaskHandle() == s_other_shell) return s_other_stop();
    if (xTaskGetCurrentTaskHandle() != s_shell) return false;
    bool stop = false;
    char c;
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    while (usb_serial_jtag_read_bytes(&c, 1, 0) == 1) stop = stop || c == CTRL_C || c == ESCAPE;
#else
    while (uart_read_bytes(CONFIG_ESP_CONSOLE_UART_NUM, &c, 1, 0) == 1) stop = stop || c == CTRL_C || c == ESCAPE;
#endif
    return stop;
}

static esp_err_t open_console(void)
{
    fflush(stdout);
    fsync(fileno(stdout));
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    usb_serial_jtag_vfs_set_rx_line_endings(ESP_LINE_ENDINGS_CR);
    usb_serial_jtag_vfs_set_tx_line_endings(ESP_LINE_ENDINGS_CRLF);
    fcntl(fileno(stdout), F_SETFL, 0);
    fcntl(fileno(stdin), F_SETFL, 0);
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    esp_err_t err = usb_serial_jtag_driver_install(&config);
    if (err == ESP_OK) usb_serial_jtag_vfs_use_driver();
#else
    uart_vfs_dev_port_set_rx_line_endings(CONFIG_ESP_CONSOLE_UART_NUM, ESP_LINE_ENDINGS_CR);
    uart_vfs_dev_port_set_tx_line_endings(CONFIG_ESP_CONSOLE_UART_NUM, ESP_LINE_ENDINGS_CRLF);
    esp_err_t err = uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 1024, 0, 0, NULL, 0);
    if (err == ESP_OK) uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);
#endif
    setvbuf(stdin, NULL, _IONBF, 0);
    return err;
}

/* Completes the last word of the line with file names. linenoise replaces the whole line. */
static void complete_path(const char *line, linenoiseCompletions *out)
{
    const char *space = strrchr(line, ' ');
    const char *word = space ? space + 1 : line;
    const char *slash = strrchr(word, '/');
    const char *prefix = slash ? slash + 1 : word;
    char dir[EOS_PATH_MAX];
    if (slash) {
        size_t len = slash == word ? 1 : (size_t)(slash - word);
        if (len >= sizeof(dir)) return;
        memcpy(dir, word, len);
        dir[len] = '\0';
    } else {
        strlcpy(dir, eos_path_cwd(), sizeof(dir));
    }
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (strncmp(entry->d_name, prefix, strlen(prefix)) != 0) continue;
        if (entry->d_name[0] == '.' && prefix[0] != '.') continue;
        char completed[LINE_MAX_LENGTH];
        int len = snprintf(completed, sizeof(completed), "%.*s%s%s", (int)(prefix - line), line, entry->d_name,
                           entry->d_type == DT_DIR ? "/" : "");
        if (len < (int)sizeof(completed)) linenoiseAddCompletion(out, completed);
    }
    closedir(d);
}

static void complete(const char *line, linenoiseCompletions *out)
{
    if (strchr(line, ' ') || strchr(line, '/')) complete_path(line, out);
    else esp_console_get_completion(line, out);
}

static void shell_task(void *arg)
{
    linenoiseSetMultiLine(1);
    linenoiseSetMaxLineLen(LINE_MAX_LENGTH);
    linenoiseSetCompletionCallback(complete);
    linenoiseHistorySetMaxLen(30);
    /* A terminal that doesn't answer to escape codes gets a plain prompt */
    if (linenoiseProbe() != 0) linenoiseSetDumbMode(1);

    printf("\nEspOS %s. Type 'help' for the commands.\n", eos_version());
    while (true) {
        char prompt[EOS_PATH_MAX + 4];
        snprintf(prompt, sizeof(prompt), "%s $ ", eos_path_cwd());
        char *line = linenoise(prompt);
        if (!line) continue;
        if (line[0]) {
            linenoiseHistoryAdd(line);
            eos_exec(line);
            fflush(stdout);
        }
        linenoiseFree(line);
    }
}

esp_err_t eos_shell_start(void)
{
    esp_err_t err = open_console();
    if (err != ESP_OK) return err;
    const esp_console_config_t config = { .max_cmdline_length = LINE_MAX_LENGTH, .max_cmdline_args = 32 };
    err = esp_console_init(&config);
    if (err == ESP_OK) err = eos_exec_init();
    if (err == ESP_OK) err = eos_commands_register();
    if (err != ESP_OK) return err;
    return xTaskCreate(shell_task, "shell", EOS_SHELL_STACK, NULL, 5, &s_shell) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
