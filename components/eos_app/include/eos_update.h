/*
 * Updating EspOS over the network, on the boards with two places for it in flash ("os" and "os2", partitions/16mb.csv).
 * The new version is the one published on the site for the board, checked against its SHA-256, written beside the one
 * that runs; should it not start, the bootloader goes back to the one before.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    char version[32];
    uint32_t size;
    char sha256[65];
    bool newer;                 /* than the one that runs */
} eos_update_t;

/** False where flash has one place only, or was laid out before: a flash by USB changes that */
bool eos_update_supported(void);
/** Where the versions are: the setting "update", or else the project's site for this board. Ends with "/". */
void eos_update_url(char *out, size_t size);
esp_err_t eos_update_set_url(const char *url);
/** Asks what is published. @return ESP_ERR_NOT_FOUND when nothing is, or as eos_http_get() */
esp_err_t eos_update_check(eos_update_t *out);
/**
 * Receives and writes it, then selects it: esp_restart() starts it. Takes a while.
 * @param progress called with 0 to 100, or NULL
 * @return ESP_ERR_INVALID_CRC when what came is not what was announced, ESP_ERR_INVALID_SIZE when it doesn't fit
 */
esp_err_t eos_update_install(const eos_update_t *update, void (*progress)(int percent, void *context), void *context);

/** Early in the start: goes to the place of the version that last worked, when another one was selected */
void eos_update_boot(void);
/** Once the system is up: this version works, and stays */
void eos_update_started(void);
