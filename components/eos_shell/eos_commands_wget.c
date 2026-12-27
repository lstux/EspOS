/* wget: downloads a file */
#include "eos_commands.h"
#include "eos.h"
#include "eos_http.h"
#include "eos_shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PROGRESS_MS 250
#define FIRST_PROGRESS_MS 1000      /* a quick download prints only its result */

typedef struct { bool shown, quiet; TickType_t next; } progress_t;

static bool on_progress(size_t received, size_t total, void *ctx)
{
    progress_t *progress = ctx;
    if (eos_shell_wants_stop()) return false;
    const TickType_t now = xTaskGetTickCount();
    if (progress->quiet || (int32_t)(now - progress->next) < 0) return true;
    progress->next = now + pdMS_TO_TICKS(PROGRESS_MS);
    progress->shown = true;
    if (total) printf("\r%3u %%  %u of %u KB  ", (unsigned)((uint64_t)received * 100 / total), (unsigned)(received / 1024), (unsigned)(total / 1024));
    else if (received) printf("\r%u KB  ", (unsigned)(received / 1024));
    else printf("\rconnecting...  ");
    fflush(stdout);
    return true;
}

/* The name at the end of the address, without what follows '?' or '#' */
static void name_from_url(const char *url, char *out, size_t size)
{
    const char *host = strstr(url, "://") + 3;
    const char *end = host + strcspn(host, "?#");
    const char *name = end;
    while (name > host && name[-1] != '/') name--;
    if (name == host || name == end) strlcpy(out, "index.html", size);      /* only a server, or a folder */
    else snprintf(out, size, "%.*s", (int)(end - name), name);
}

static const char *reason(esp_err_t err)
{
    switch (err) {
        case ESP_ERR_NOT_FOUND: return "the server has no such file";
        case ESP_ERR_INVALID_RESPONSE: return "refused by the server";
        case ESP_ERR_INVALID_SIZE: return "too large to print, use -O <file>";
        case ESP_ERR_INVALID_STATE: return "cannot write the file: no such directory, or no room left";
        case ESP_ERR_INVALID_ARG: return "not an http or https address";
        case ESP_ERR_NOT_FINISHED: return "stopped";
        case ESP_ERR_NO_MEM: return "not enough RAM";
        default: return "no answer, connection lost or invalid certificate";
    }
}

int cmd_wget(int argc, char **argv)
{
    const char *output = NULL, *address = NULL;
    bool valid = true;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-O") == 0 && i + 1 < argc) output = argv[++i];
        else if (argv[i][0] != '-' && !address) address = argv[i];
        else valid = false;
    }
    if (!valid || !address) {
        printf("usage: wget [-O <file>] <url>   Ctrl+C or Esc to stop\n"
               "       wget -O - <url>          print it\n");
        return 2;
    }
    char *url;
    if (asprintf(&url, "%s%s", strstr(address, "://") ? "" : "http://", address) < 0) return 1;

    const bool print = output && strcmp(output, "-") == 0;
    /* Not in a file: only a terminal can rewrite a line */
    progress_t progress = { .quiet = print || fileno(stdout) > STDERR_FILENO, .next = xTaskGetTickCount() + pdMS_TO_TICKS(FIRST_PROGRESS_MS) };
    const eos_http_options_t options = { .progress = on_progress, .ctx = &progress };
    char path[EOS_PATH_MAX];
    size_t size = 0;
    esp_err_t err;
    if (print) {
        uint8_t *data;
        err = eos_http_get(url, &options, &data, &size);
        if (err == ESP_OK) fwrite(data, 1, size, stdout);
        free(data);
    } else {
        char name[EOS_PATH_MAX];
        struct stat info;
        bool fits = true;
        name_from_url(url, name, sizeof(name));
        if (!output) strlcpy(path, name, sizeof(path));
        else if (stat(output, &info) == 0 && S_ISDIR(info.st_mode)) fits = snprintf(path, sizeof(path), "%s/%s", output, name) < (int)sizeof(path);
        else strlcpy(path, output, sizeof(path));
        err = fits ? eos_http_download(url, path, &options, &size) : ESP_ERR_INVALID_STATE;
    }
    free(url);
    if (progress.shown) printf("\r%32s\r", "");
    if (err != ESP_OK) printf("wget: %s\n", reason(err));
    else if (!print) printf("%s: %u bytes\n", path, (unsigned)size);
    return err == ESP_OK ? 0 : 1;
}
