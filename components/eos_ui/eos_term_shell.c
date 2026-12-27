/* The shell on the board's own screen. It runs the same commands as the USB one, in its own task. */
#include "eos_term.h"
#include "eos_ui_text.h"
#include "eos.h"
#include "eos_shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define LINE_SIZE 256
#define HISTORY_SIZE 10

/* A key, or a command from eos_term_shell_run(), made with strdup() */
typedef struct { eos_key_t key; char *line; } event_t;

static QueueHandle_t s_events;
static char *s_next_line;           /* a command that came while another one was running */
static volatile bool s_waits;
static char *s_history[HISTORY_SIZE];
static int s_history_count;

/* ---- stdin and stdout of the commands ---- */

static int stream_write(void *ctx, const char *data, int len)
{
    eos_term_write(data, len);
    return len;
}

static int stream_read(void *ctx, char *out, int size)
{
    while (true) {
        event_t event;
        s_waits = true;
        xQueueReceive(s_events, &event, portMAX_DELAY);
        s_waits = false;
        if (event.line) {
            free(s_next_line);
            s_next_line = event.line;
            continue;
        }
        eos_key_t key = event.key;
        if (key == EOS_KEY_ESC || key == EOS_KEY_BACK) return 0;
        if (key == EOS_KEY_OK || key == EOS_KEY_ENTER) key = '\n';
        if (key == EOS_KEY_NEXT || key == EOS_KEY_DOWN) key = ' ';
        if (key != '\n' && !eos_key_is_char(key)) continue;
        if (key < 0x80 || size < 2) {
            out[0] = key < 0x80 ? key : '?';
            return 1;
        }
        out[0] = 0xC0 | key >> 6;
        out[1] = 0x80 | (key & 0x3F);
        return 2;
    }
}

static bool wants_stop(void)
{
    bool stop = false;
    event_t event;
    while (xQueueReceive(s_events, &event, 0) == pdTRUE) {
        if (event.line) {
            free(s_next_line);
            s_next_line = event.line;
        } else if (event.key == EOS_KEY_ESC || event.key == EOS_KEY_BACK) {
            stop = true;
        }
    }
    return stop;
}

/* ---- Line editor ---- */

static void print(const char *text) { eos_term_write(text, strlen(text)); }

static size_t char_count(const char *text)
{
    size_t count = 0;
    for (; *text; text++) count += (*text & 0xC0) != 0x80;
    return count;
}

static void erase_line(char *line)
{
    for (size_t i = char_count(line); i > 0; i--) print("\b \b");
    line[0] = '\0';
}

static void add_to_history(const char *line)
{
    if (s_history_count > 0 && strcmp(s_history[s_history_count - 1], line) == 0) return;
    char *copy = strdup(line);
    if (!copy) return;
    if (s_history_count == HISTORY_SIZE) {
        free(s_history[0]);
        memmove(s_history, s_history + 1, sizeof(s_history) - sizeof(s_history[0]));
        s_history_count--;
    }
    s_history[s_history_count++] = copy;
}

/* Waits for a complete line: typed, or sent by the interface */
static void read_line(char *line)
{
    int history = s_history_count;
    line[0] = '\0';
    while (true) {
        event_t event = { .line = s_next_line };
        s_next_line = NULL;
        if (!event.line) xQueueReceive(s_events, &event, portMAX_DELAY);
        if (event.line) {
            erase_line(line);
            strlcpy(line, event.line, LINE_SIZE);
            free(event.line);
            print(line);
            return;
        }
        const eos_key_t key = event.key;
        const size_t len = strlen(line);
        if (eos_key_is_char(key)) {
            char text[3] = { key };
            if (key >= 0x80) {
                text[0] = 0xC0 | key >> 6;
                text[1] = 0x80 | (key & 0x3F);
            }
            if (len + strlen(text) >= LINE_SIZE) continue;
            strcpy(line + len, text);
            print(text);
        } else if (key == EOS_KEY_BACKSPACE && len > 0) {
            size_t end = len - 1;
            while (end > 0 && (line[end] & 0xC0) == 0x80) end--;
            line[end] = '\0';
            print("\b \b");
        } else if (key == EOS_KEY_ESC) {
            erase_line(line);
        } else if ((key == EOS_KEY_UP && history > 0) || (key == EOS_KEY_DOWN && history < s_history_count)) {
            history += key == EOS_KEY_UP ? -1 : 1;
            erase_line(line);
            if (history < s_history_count) strlcpy(line, s_history[history], LINE_SIZE);
            print(line);
        } else if (key == EOS_KEY_ENTER || key == EOS_KEY_OK) {
            return;
        }
    }
}

static void shell_task(void *arg)
{
    static char line[LINE_SIZE];
    eos_shell_on_stop(xTaskGetCurrentTaskHandle(), wants_stop);
    stdin = funopen(NULL, stream_read, NULL, NULL, NULL);
    stdout = funopen(NULL, NULL, stream_write, NULL, NULL);
    if (!stdin || !stdout) abort();
    setvbuf(stdin, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IOLBF, 128);
    printf(TXT_TERMINAL_GREETING, eos_version());
    while (true) {
        printf("%s $ ", eos_path_cwd());
        fflush(stdout);
        read_line(line);
        print("\n");
        if (!line[0]) continue;
        add_to_history(line);
        eos_exec(line);
        fflush(stdout);
        clearerr(stdin);
    }
}

esp_err_t eos_term_shell_start(void)
{
    if (s_events) return ESP_OK;
    s_events = xQueueCreate(32, sizeof(event_t));
    if (!s_events) return ESP_ERR_NO_MEM;
    return xTaskCreate(shell_task, "screen_shell", EOS_SHELL_STACK, NULL, 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

void eos_term_shell_key(eos_key_t key)
{
    const event_t event = { .key = key };
    if (s_events) xQueueSend(s_events, &event, 0);
}

void eos_term_shell_run(const char *line)
{
    const event_t event = { .line = strdup(line) };
    if (event.line && (!s_events || xQueueSend(s_events, &event, 0) != pdTRUE)) free(event.line);
}

bool eos_term_shell_waits(void) { return s_waits; }
