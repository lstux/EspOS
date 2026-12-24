#pragma once

#include <stdbool.h>
#include "esp_err.h"

/** Exports the EspOS API to ELF apps. Call once. */
esp_err_t eos_apps_init(void);

typedef void (*eos_apps_visit_t)(const char *path, bool standalone, void *ctx);
/** Calls @a visit for each app in /data/bin and /sd/bin. */
void eos_apps_list(eos_apps_visit_t visit, void *ctx);

/** Finds an app by path, or by name in the current directory, /data/bin and /sd/bin (".elf" is optional). */
bool eos_apps_find(const char *name, char *out, size_t size);

/**
 * Loads an ELF app, runs it in the calling task and unloads it.
 * @param[out] ret what the app returned
 */
esp_err_t eos_apps_run_elf(const char *path, int argc, char **argv, int *ret);

/**
 * Copies a standalone image to the "app" partition and restarts on it. The copy is skipped when the
 * partition already holds this image. Only returns on failure.
 */
esp_err_t eos_apps_run_image(const char *path);
