#include "eos_exec.h"
#include "eos.h"
#include "eos_app.h"
#include "eos_apps.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "esp_console.h"

#define MAX_ARGS 32
#define PIPE_FILES 2

int eos_exec_elf(const char *path, int argc, char **argv)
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

static int run_simple(char *command)
{
    int ret = 0;
    esp_err_t err = esp_console_run(command, &ret);
    if (err == ESP_OK) return ret;
    if (err == ESP_ERR_INVALID_ARG) return 0;       /* only spaces */
    if (err != ESP_ERR_NOT_FOUND) {
        printf("cannot run: %s\n", esp_err_to_name(err));
        return 1;
    }
    char *copy = strdup(command);
    if (!copy) return 1;
    char *argv[MAX_ARGS + 1] = { 0 };
    int argc = esp_console_split_argv(copy, argv, MAX_ARGS);
    char path[EOS_PATH_MAX];
    if (eos_apps_find(argv[0], path, sizeof(path))) {
        ret = eos_exec_elf(path, argc, argv);
    } else {
        printf("%s: command not found\n", argv[0]);
        ret = 127;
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
    ret = run_simple(command);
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

/* The stages run one after the other, through files: there is only one shell task */
int eos_exec(const char *line)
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
