#include "eos_exec.h"
#include "eos.h"
#include "eos_app.h"
#include "eos_apps.h"
#include "eos_shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "esp_console.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define MAX_ARGS 32
#define PIPE_FILES 2

/* s_shell_lock: esp_console's buffers and the pipe files, shared by the USB shell and the one on the screen.
 * s_app_lock: one ELF app at a time. */
static SemaphoreHandle_t s_shell_lock, s_app_lock;

static void take(SemaphoreHandle_t lock, const char *what)
{
    if (xSemaphoreTake(lock, 0) == pdTRUE) return;
    printf("waiting for the %s of the other shell...\n", what);
    fflush(stdout);
    xSemaphoreTake(lock, portMAX_DELAY);
}

static int run_elf(const char *path, int argc, char **argv)
{
    int ret = 0;
    esp_err_t err = eos_apps_run_elf(path, argc, argv, &ret);
    if (err == ESP_ERR_NO_MEM) {
        eos_info_t info;
        eos_info(&info);
        printf("%s: not enough RAM for its code (largest free block: %u KB)\n", argv[0], (unsigned)(info.exec_largest / 1024));
        return 126;
    }
    if (err != ESP_OK) {
        printf("%s: cannot be loaded: not an EspOS app for this chip, or it needs a missing function\n", argv[0]);
        return 126;
    }
    if (ret == EOS_APP_BAD_ABI) printf("%s: built for another version of EspOS, please rebuild it\n", argv[0]);
    return ret;
}

static bool has_suffix(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcasecmp(s + a - b, suffix) == 0;
}

static int run_image(const char *path, const char *name)
{
    esp_err_t err = eos_apps_run_image(path);
    printf("app: %s: %s\n", name, err == ESP_ERR_INVALID_SIZE ? "too large for the app partition"
                                 : err == ESP_ERR_INVALID_ARG ? "not an image for this chip"
                                 : esp_err_to_name(err));
    return 126;
}

/* An app can run for long: unless it is in a pipeline, the other shell stays usable meanwhile */
static int run_app(const char *path, int argc, char **argv, bool in_pipeline)
{
    if (has_suffix(path, ".bin")) return run_image(path, argv[0]);
    if (in_pipeline) return run_elf(path, argc, argv);
    xSemaphoreGive(s_shell_lock);
    take(s_app_lock, "app");
    int ret = run_elf(path, argc, argv);
    xSemaphoreGive(s_app_lock);
    xSemaphoreTake(s_shell_lock, portMAX_DELAY);
    return ret;
}

static int run_simple(const char *command, bool in_pipeline)
{
    char *copy = strdup(command);
    if (!copy) return 1;
    char *argv[MAX_ARGS + 1] = { 0 };
    int argc = esp_console_split_argv(copy, argv, MAX_ARGS);
    int ret = 0;
    char path[EOS_PATH_MAX];
    if (argc == 0) {
        /* only spaces */
    } else if (argc >= 3 && strcmp(argv[0], "app") == 0 && strcmp(argv[1], "run") == 0) {
        /* Not left to esp_console, whose buffer holds the arguments: the app may outlive the next command */
        if (eos_apps_find(argv[2], path, sizeof(path))) {
            ret = run_app(path, argc - 2, argv + 2, in_pipeline);
        } else {
            printf("app: %s: not found\n", argv[2]);
            ret = 127;
        }
    } else {
        esp_err_t err = esp_console_run(command, &ret);
        if (err == ESP_ERR_NOT_FOUND && eos_apps_find(argv[0], path, sizeof(path))) {
            ret = run_app(path, argc, argv, in_pipeline);
        } else if (err == ESP_ERR_NOT_FOUND) {
            printf("%s: command not found\n", argv[0]);
            ret = 127;
        } else if (err != ESP_OK) {
            printf("cannot run: %s\n", esp_err_to_name(err));
            ret = 1;
        }
    }
    free(copy);
    return ret;
}

/* The first of @a chars outside quotes, or NULL */
static char *find_unquoted(char *s, const char *chars)
{
    char quote = 0;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) { s++; continue; }
        if (quote) {
            if (*s == quote) quote = 0;
        } else if (*s == '"' || *s == '\'') {
            quote = *s;
        } else if (strchr(chars, *s)) {
            return s;
        }
    }
    return NULL;
}

/* Cuts the redirections out of @a command. @return false on a syntax error */
static bool take_redirections(char *command, char **in, char **out, bool *append)
{
    char *p = command;
    while ((p = find_unquoted(p, "<>")) != NULL) {
        const bool is_input = *p == '<';
        *p++ = ' ';
        if (!is_input) {
            *append = *p == '>';
            if (*append) *p++ = ' ';
        }
        while (*p == ' ') p++;
        size_t len = strcspn(p, " <>");
        if (len == 0) return false;
        char *name = strndup(p, len);
        if (!name) return false;
        memset(p, ' ', len);
        char **slot = is_input ? in : out;
        free(*slot);
        *slot = name;
        p += len;
    }
    return true;
}

/* Runs one stage of a pipeline. The streams belong to the calling task, so other tasks keep theirs. */
static int run_stage(char *command, const char *pipe_in, const char *pipe_out)
{
    char *in = NULL, *out = NULL;
    bool append = false;
    int ret = 2;
    FILE *old_in = stdin, *old_out = stdout;
    FILE *new_in = NULL, *new_out = NULL;

    if (!take_redirections(command, &in, &out, &append)) {
        printf("syntax error near the redirection\n");
        goto done;
    }
    const char *in_path = in ? in : pipe_in;
    const char *out_path = out ? out : pipe_out;
    if (in_path && !(new_in = fopen(in_path, "r"))) {
        printf("%s: cannot open\n", in_path);
        goto done;
    }
    if (out_path && !(new_out = fopen(out_path, append ? "a" : "w"))) {
        printf("%s: cannot create\n", out_path);
        goto done;
    }
    if (new_in) stdin = new_in;
    if (new_out) stdout = new_out;
    ret = run_simple(command, pipe_in || pipe_out);
    fflush(stdout);
    stdin = old_in;
    stdout = old_out;
done:
    if (new_in) fclose(new_in);
    if (new_out && fclose(new_out) != 0) {
        printf("write error: is the disk full?\n");
        ret = 1;
    }
    free(in);
    free(out);
    return ret;
}

/* The stages run one after the other, through files */
static int run_line(const char *line)
{
    static const char *const files[PIPE_FILES] = { "/data/.pipe0", "/data/.pipe1" };
    char *copy = strdup(line);
    if (!copy) return 1;
    char *stage = copy;
    int ret = 0;
    int index = 0;
    while (stage) {
        char *bar = find_unquoted(stage, "|");
        if (bar) *bar = '\0';
        ret = run_stage(stage, index > 0 ? files[(index - 1) % PIPE_FILES] : NULL, bar ? files[index % PIPE_FILES] : NULL);
        stage = bar ? bar + 1 : NULL;
        index++;
    }
    if (index > 1) {
        for (int i = 0; i < PIPE_FILES; i++) unlink(files[i]);
    }
    free(copy);
    return ret;
}

esp_err_t eos_exec_init(void)
{
    s_shell_lock = xSemaphoreCreateMutex();
    s_app_lock = xSemaphoreCreateMutex();
    return s_shell_lock && s_app_lock ? ESP_OK : ESP_ERR_NO_MEM;
}

int eos_exec(const char *line)
{
    if (!s_shell_lock) return 1;        /* the web server starts before the shell */
    take(s_shell_lock, "command");
    int ret = run_line(line);
    xSemaphoreGive(s_shell_lock);
    return ret;
}
