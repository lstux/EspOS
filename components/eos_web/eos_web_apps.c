/* Lists the apps, and runs one at a time in a task of its own that keeps the end of what it prints. */
#include "eos_web_priv.h"
#include "eos.h"
#include "eos_apps.h"
#include "eos_shell.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define OUTPUT_SIZE 4096

static struct {
    SemaphoreHandle_t lock;
    bool running;
    int result;
    char path[EOS_PATH_MAX];
    char *output;               /* OUTPUT_SIZE + 1 bytes, kept until the next run */
    size_t length;
} s_run;

esp_err_t eos_web_apps_init(void)
{
    s_run.lock = xSemaphoreCreateMutex();
    return s_run.lock ? ESP_OK : ESP_ERR_NO_MEM;
}

static int keep_output(void *ctx, const char *data, int size)
{
    const char *from = data;
    size_t len = size;
    if (len > OUTPUT_SIZE) {
        from += len - OUTPUT_SIZE;
        len = OUTPUT_SIZE;
    }
    xSemaphoreTake(s_run.lock, portMAX_DELAY);
    if (s_run.length + len > OUTPUT_SIZE) {
        /* Makes room for more than needed, so that not every line moves the whole buffer */
        size_t drop = s_run.length + len - OUTPUT_SIZE + OUTPUT_SIZE / 4;
        if (drop > s_run.length) drop = s_run.length;
        s_run.length -= drop;
        memmove(s_run.output, s_run.output + drop, s_run.length);
    }
    for (size_t i = 0; i < len; i++) s_run.output[s_run.length++] = from[i] ? from[i] : '?';
    s_run.output[s_run.length] = '\0';
    xSemaphoreGive(s_run.lock);
    return size;
}

static int no_input(void *ctx, char *out, int size) { return 0; }

/* "app run" with the path in quotes */
static char *command_for(const char *path)
{
    char *command = malloc(2 * strlen(path) + 12);
    if (!command) return NULL;
    char *p = stpcpy(command, "app run \"");
    for (; *path; path++) {
        if (*path == '"' || *path == '\\') *p++ = '\\';
        *p++ = *path;
    }
    strcpy(p, "\"");
    return command;
}

static void run_task(void *arg)
{
    char *command = arg;
    int result = 1;
    FILE *old_in = stdin, *old_out = stdout;
    FILE *in = funopen(NULL, no_input, NULL, NULL, NULL), *out = funopen(NULL, NULL, keep_output, NULL, NULL);
    if (in && out) {
        setvbuf(out, NULL, _IOLBF, 128);
        stdin = in;
        stdout = out;
        result = eos_exec(command);
        fflush(stdout);
        stdin = old_in;
        stdout = old_out;
    }
    if (in) fclose(in);
    if (out) fclose(out);
    free(command);
    xSemaphoreTake(s_run.lock, portMAX_DELAY);
    s_run.result = result;
    s_run.running = false;
    xSemaphoreGive(s_run.lock);
    vTaskDelete(NULL);
}

static void add_app(const char *path, bool standalone, void *ctx)
{
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "path", path);
    cJSON_AddBoolToObject(item, "standalone", standalone);
    cJSON_AddItemToArray(ctx, item);
}

esp_err_t eos_web_get_apps(httpd_req_t *req)
{
    cJSON *json = cJSON_CreateArray();
    if (json) eos_apps_list(add_app, json);
    return eos_web_send_json(req, json);
}

esp_err_t eos_web_get_run(httpd_req_t *req)
{
    cJSON *json = cJSON_CreateObject();
    xSemaphoreTake(s_run.lock, portMAX_DELAY);
    cJSON_AddStringToObject(json, "path", s_run.path);
    cJSON_AddBoolToObject(json, "running", s_run.running);
    cJSON_AddNumberToObject(json, "result", s_run.result);
    cJSON_AddStringToObject(json, "output", s_run.output ? s_run.output : "");
    xSemaphoreGive(s_run.lock);
    return eos_web_send_json(req, json);
}

/* POST /api/run {"path": "..."} */
esp_err_t eos_web_post_run(httpd_req_t *req)
{
    esp_err_t err;
    cJSON *json = eos_web_read_json(req, &err);
    if (!json) return err;
    char path[EOS_PATH_MAX];
    const char *given = cJSON_GetStringValue(cJSON_GetObjectItem(json, "path"));
    const bool found = given && given[0] == '/' && eos_apps_find(given, path, sizeof(path));
    cJSON_Delete(json);
    if (!found) return eos_web_send_error(req, "404 Not Found", "missing");

    /* Only this server starts runs, one request at a time */
    xSemaphoreTake(s_run.lock, portMAX_DELAY);
    const bool running = s_run.running;
    xSemaphoreGive(s_run.lock);
    if (running) return eos_web_send_error(req, "409 Conflict", "running");

    if (!s_run.output) s_run.output = malloc(OUTPUT_SIZE + 1);
    char *command = command_for(path);
    if (s_run.output && command) {
        s_run.output[0] = '\0';
        s_run.length = 0;
        s_run.result = 0;
        strcpy(s_run.path, path);
        s_run.running = true;
        if (xTaskCreate(run_task, "web_app", EOS_SHELL_STACK, command, 3, NULL) == pdPASS) return eos_web_get_run(req);
        s_run.running = false;
    }
    free(command);
    return eos_web_send_error(req, "503 Service Unavailable", "memory");
}
