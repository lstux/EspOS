/*
 * Downloads over HTTP and HTTPS, for the apps and the system.
 *
 *     uint8_t *data;
 *     size_t size;
 *     if (eos_http_get("https://example.org/a.json", NULL, &data, &size) == ESP_OK) { ...; free(data); }
 *
 * The transfer runs in a task of the system: the app needs no large stack, and can draw meanwhile.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Called about 25 times per second in the task that called eos_http_get(), from the start, the connection included.
 * @param total 0 while it is not known
 * @return false to give up
 */
typedef bool (*eos_http_progress_t)(size_t received, size_t total, void *ctx);

typedef struct {
    uint32_t timeout_ms;            /* longest silence of the server. 0: 15 s */
    size_t max_size;                /* 0: 256 KB in memory, no limit in a file */
    eos_http_progress_t progress;   /* can be NULL */
    void *ctx;                      /* given to progress */
} eos_http_options_t;

/**
 * Downloads a file into memory. Checks the certificate of an https server. Follows redirections, but from https only
 * to a full https:// address.
 * The connection stays open for a few seconds, so that several files of one server come fast.
 * One download at a time: another task waits for its turn.
 *
 * @param options NULL for the defaults
 * @param[out] data to free(), NULL on failure. One zero byte follows it, so a text can be read as a string.
 * @return ESP_ERR_NOT_FOUND when the server has no such file, ESP_ERR_INVALID_RESPONSE for its other refusals,
 *         ESP_ERR_INVALID_SIZE above max_size, ESP_ERR_NOT_FINISHED when progress gave up, ESP_ERR_NO_MEM,
 *         ESP_ERR_NOT_SUPPORTED on a board without this function, ESP_FAIL when the network or the server doesn't answer
 */
esp_err_t eos_http_get(const char *url, const eos_http_options_t *options, uint8_t **data, size_t *size);

/**
 * Downloads into a file, without keeping it in memory. A file that was there is replaced only once the new one is
 * complete: meanwhile, that one has ".part" after its name.
 *
 * @param options as for eos_http_get()
 * @param[out] size of the file. Can be NULL
 * @return as eos_http_get(), and ESP_ERR_INVALID_STATE when the file can't be written: no such folder, no room left
 */
esp_err_t eos_http_download(const char *url, const char *path, const eos_http_options_t *options, size_t *size);

#ifdef __cplusplus
}
#endif
