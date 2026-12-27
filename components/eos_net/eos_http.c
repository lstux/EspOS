#include "eos_http.h"
#include "sdkconfig.h"

#if CONFIG_EOS_HTTP_CLIENT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "eos.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define STACK 8192                  /* the TLS handshake needs a large one */
#define TICK_MS 40
#define IDLE_MS 5000                /* how long the connection is kept for the next file */
#define DEFAULT_TIMEOUT_MS 15000
#define DEFAULT_MAX_SIZE (256 * 1024)

/* Shared by the caller and the task. The last one to leave frees it, as the caller can give up first. */
typedef struct {
    char *url;
    uint32_t timeout_ms;
    size_t max_size;
    SemaphoreHandle_t done;
    char *path, *part;          /* of the file to write, and its name until it is complete. NULL: into memory */
    FILE *file;
    uint8_t *data;
    size_t size, capacity;
    esp_err_t err;
    volatile size_t received, total;
    volatile bool abandoned;
    int users;
} job_t;

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t s_lock;    /* held during a call to eos_http_get(), and while the task ends */
static QueueHandle_t s_jobs;
static bool s_running;

static void release(job_t *job)
{
    portENTER_CRITICAL(&s_mux);
    const bool last = --job->users == 0;
    portEXIT_CRITICAL(&s_mux);
    if (!last) return;
    if (job->done) vSemaphoreDelete(job->done);
    free(job->url);
    free(job->path);
    free(job->part);
    free(job->data);
    free(job);
}

static esp_err_t open_file(job_t *job, int64_t announced)
{
    uint64_t total, used;
    if (announced > 0 && strncmp(job->path, "/data/", 6) == 0 && eos_fs_usage("/data", &total, &used) == ESP_OK
        && (uint64_t)announced > total - used) return ESP_ERR_INVALID_STATE;
    job->file = fopen(job->part, "wb");
    return job->file ? ESP_OK : ESP_ERR_INVALID_STATE;
}

/* The file gets its name only once it is complete: a failure leaves the one that was there. */
static void close_file(job_t *job)
{
    if (job->err == ESP_OK && !job->file) job->err = open_file(job, 0);     /* an empty file */
    if (!job->file) return;
    const bool written = fclose(job->file) == 0;
    job->file = NULL;
    if (job->err == ESP_OK && job->abandoned) job->err = ESP_ERR_NOT_FINISHED;
    if (job->err == ESP_OK && !written) job->err = ESP_ERR_INVALID_STATE;
    if (job->err == ESP_OK) {
        struct stat info;
        if (stat(job->path, &info) == 0 && !S_ISDIR(info.st_mode)) unlink(job->path);       /* FAT doesn't replace a file */
        if (rename(job->part, job->path) != 0) job->err = ESP_ERR_INVALID_STATE;
    }
    if (job->err != ESP_OK) unlink(job->part);
}

static esp_err_t append(job_t *job, const void *data, size_t length, int64_t announced)
{
    if (length > job->max_size - job->size) return ESP_ERR_INVALID_SIZE;
    if (job->path) {
        const esp_err_t err = job->file ? ESP_OK : open_file(job, announced);
        if (err != ESP_OK) return err;
        if (fwrite(data, 1, length, job->file) != length) return ESP_ERR_INVALID_STATE;
        job->size += length;
        return ESP_OK;
    }
    if (job->size + length + 1 > job->capacity) {
        size_t wanted = announced > 0 && announced <= job->max_size ? announced + 1 : 0;
        if (wanted < job->size + length + 1) wanted = (job->size + length) * 3 / 2 + 1024;
        uint8_t *larger = realloc(job->data, wanted);
        if (!larger) return ESP_ERR_NO_MEM;
        job->data = larger;
        job->capacity = wanted;
    }
    memcpy(job->data + job->size, data, length);
    job->size += length;
    job->data[job->size] = 0;
    return ESP_OK;
}

static esp_err_t on_event(esp_http_client_event_t *event)
{
    job_t *job = *(job_t **)event->user_data;
    if (event->event_id != HTTP_EVENT_ON_DATA || !job) return ESP_OK;
    /* Not the text that comes with a redirection or an error */
    if (esp_http_client_get_status_code(event->client) != 200) return ESP_OK;
    const int64_t announced = esp_http_client_get_content_length(event->client);
    if (job->err == ESP_OK) job->err = job->abandoned ? ESP_ERR_NOT_FINISHED : append(job, event->data, event->data_len, announced);
    if (job->err != ESP_OK) {
        /* No need for the rest */
        shutdown(esp_http_client_get_socket(event->client), SHUT_RDWR);
        return ESP_OK;
    }
    job->received = job->size;
    job->total = announced > 0 ? announced : 0;
    return ESP_OK;
}

/* @param client kept from one job to the next, NULL when there is no connection */
static void run(job_t *job, esp_http_client_handle_t *client, job_t **current)
{
    *current = job;
    for (int attempt = 0; attempt < 2; attempt++) {
        const bool reused = *client != NULL;
        if (!reused) {
            const esp_http_client_config_t config = {
                .url = job->url, .timeout_ms = job->timeout_ms, .event_handler = on_event, .user_data = current,
                .crt_bundle_attach = esp_crt_bundle_attach, .buffer_size = 2048, .buffer_size_tx = 1024, .keep_alive_enable = true,
                .user_agent = "EspOS",
            };
            *client = esp_http_client_init(&config);
        } else if (esp_http_client_set_url(*client, job->url) != ESP_OK) {
            esp_http_client_cleanup(*client);
            *client = NULL;
            continue;
        }
        if (!*client) {
            job->err = ESP_ERR_INVALID_ARG;
            break;
        }
        esp_http_client_set_timeout_ms(*client, job->timeout_ms);
        esp_http_client_reset_redirect_counter(*client);
        esp_err_t err = esp_http_client_perform(*client);
        const int status = esp_http_client_get_status_code(*client);
        if (err == ESP_OK && job->err == ESP_OK) {
            if (status == 404 || status == 410) job->err = ESP_ERR_NOT_FOUND;
            else if (status != 200) job->err = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        esp_http_client_cleanup(*client);
        *client = NULL;
        if (job->err != ESP_OK) break;
        /* The server may have closed the connection that was kept */
        if (!reused || job->abandoned || job->size) {
            job->err = err == ESP_ERR_NO_MEM ? err : ESP_FAIL;
            break;
        }
    }
    *current = NULL;
}

static void http_task(void *arg)
{
    esp_http_client_handle_t client = NULL;
    job_t *current = NULL;
    job_t *job;
    while (true) {
        if (xQueueReceive(s_jobs, &job, pdMS_TO_TICKS(IDLE_MS)) == pdTRUE) {
            if (!job->abandoned) {
                run(job, &client, &current);
                if (job->path) close_file(job);
            }
            xSemaphoreGive(job->done);
            release(job);
            continue;
        }
        if (xSemaphoreTake(s_lock, 0) != pdTRUE) continue;      /* somebody is about to send a job */
        if (uxQueueMessagesWaiting(s_jobs) == 0) break;
        xSemaphoreGive(s_lock);
    }
    if (client) esp_http_client_cleanup(client);
    s_running = false;
    xSemaphoreGive(s_lock);
    vTaskDelete(NULL);
}

/* Call with the lock held */
static esp_err_t start_task(void)
{
    if (s_running) return ESP_OK;
    static bool quiet;
    if (!quiet) {
        /* What fails is returned: these messages would land in the middle of what the shell prints */
        static const char *const tags[] = { "HTTP_CLIENT", "esp-tls", "esp-tls-mbedtls", "transport_base", "esp-x509-crt-bundle" };
        for (size_t i = 0; i < sizeof(tags) / sizeof(tags[0]); i++) esp_log_level_set(tags[i], ESP_LOG_NONE);
        quiet = true;
    }
    if (!s_jobs) s_jobs = xQueueCreate(2, sizeof(job_t *));
    if (!s_jobs) return ESP_ERR_NO_MEM;
    s_running = xTaskCreate(http_task, "http", STACK, NULL, 4, NULL) == pdPASS;
    return s_running ? ESP_OK : ESP_ERR_NO_MEM;
}

static SemaphoreHandle_t lock(void)
{
    SemaphoreHandle_t mine = s_lock ? NULL : xSemaphoreCreateBinary();
    if (mine) {
        xSemaphoreGive(mine);
        portENTER_CRITICAL(&s_mux);
        const bool first = !s_lock;
        if (first) s_lock = mine;
        portEXIT_CRITICAL(&s_mux);
        if (!first) vSemaphoreDelete(mine);
    }
    return s_lock;
}

static bool wanted(const eos_http_options_t *options, const job_t *job)
{
    return !options || !options->progress || options->progress(job ? job->received : 0, job ? job->total : 0, options->ctx);
}

/* @param path NULL to download into memory: *data is then set */
static esp_err_t download(const char *url, const char *path, const eos_http_options_t *options, uint8_t **data, size_t *size)
{
    if (strncasecmp(url, "http://", 7) != 0 && strncasecmp(url, "https://", 8) != 0) return ESP_ERR_INVALID_ARG;
    if (!lock()) return ESP_ERR_NO_MEM;
    while (xSemaphoreTake(s_lock, pdMS_TO_TICKS(TICK_MS)) != pdTRUE) {
        if (!wanted(options, NULL)) return ESP_ERR_NOT_FINISHED;
    }

    job_t *job = calloc(1, sizeof(job_t));
    if (!job) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    job->users = 1;
    job->timeout_ms = options && options->timeout_ms ? options->timeout_ms : DEFAULT_TIMEOUT_MS;
    job->max_size = options && options->max_size ? options->max_size : path ? SIZE_MAX : DEFAULT_MAX_SIZE;
    job->url = strdup(url);
    job->done = xSemaphoreCreateBinary();
    bool ready = job->url && job->done;
    if (ready && path) {
        job->path = strdup(path);
        ready = job->path && asprintf(&job->part, "%s.part", path) > 0;
    }
    esp_err_t err = ready ? start_task() : ESP_ERR_NO_MEM;
    if (err == ESP_OK) {
        job->users = 2;
        xQueueSend(s_jobs, &job, portMAX_DELAY);    /* waits when the task still has two that were given up */
        while (xSemaphoreTake(job->done, pdMS_TO_TICKS(TICK_MS)) != pdTRUE) {
            if (wanted(options, job)) continue;
            job->abandoned = true;
            err = ESP_ERR_NOT_FINISHED;
            break;
        }
        if (err == ESP_OK) err = job->err;
        if (err == ESP_OK) *size = job->size;
        if (err == ESP_OK && !path) {
            *data = job->data ? job->data : calloc(1, 1);       /* an empty file */
            job->data = NULL;
            if (!*data) err = ESP_ERR_NO_MEM;
        }
    }
    xSemaphoreGive(s_lock);
    release(job);
    return err;
}

esp_err_t eos_http_get(const char *url, const eos_http_options_t *options, uint8_t **data, size_t *size)
{
    *data = NULL;
    *size = 0;
    return download(url, NULL, options, data, size);
}

esp_err_t eos_http_download(const char *url, const char *path, const eos_http_options_t *options, size_t *size)
{
    size_t written = 0;
    char absolute[EOS_PATH_MAX];
    if (!eos_path_resolve(path, absolute, sizeof(absolute))) return ESP_ERR_INVALID_ARG;
    const esp_err_t err = download(url, absolute, options, NULL, &written);
    if (size) *size = written;
    return err;
}
#else
esp_err_t eos_http_get(const char *url, const eos_http_options_t *options, uint8_t **data, size_t *size)
{
    *data = NULL;
    *size = 0;
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t eos_http_download(const char *url, const char *path, const eos_http_options_t *options, size_t *size)
{
    if (size) *size = 0;
    return ESP_ERR_NOT_SUPPORTED;
}
#endif
