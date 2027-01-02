/*
 * EspOS public C API.
 *
 * The CLI, the web pages and the apps all use these functions. An app sees the same API whether it
 * is an ELF module loaded by the OS or a standalone image that embeds the services.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EOS_VERSION "0.20.0"

/** Raised whenever a change breaks apps that were built against an older API. */
#define EOS_ABI_VERSION 1

#define EOS_PATH_MAX 256

/* ---- System ---- */

typedef struct {
    char board[32];
    char chip[16];
    uint16_t chip_revision;     /* major * 100 + minor */
    uint8_t cores;
    uint32_t flash_size;        /* size read from the chip, in bytes */
    uint32_t psram_size;
    uint32_t ram_free;          /* internal data RAM */
    uint32_t ram_min_free;
    uint32_t exec_free;         /* internal RAM that can hold the code of an ELF app */
    uint32_t exec_largest;      /* largest single block of it */
    uint32_t uptime_s;
    uint8_t mac[6];
} eos_info_t;

typedef struct {
    /** 0 to 100. Estimated from the voltage, or in steps of 25 on an M5Stack. -1 while USB power hides the battery's own voltage. */
    int percent;
    bool charging;              /* false when the board can't tell */
    int mv;                     /* what was measured, 0 when it isn't a voltage */
} eos_battery_t;

/** Measures the battery. Takes up to 20 ms. @return false when the board has none, or can't measure it */
bool eos_battery(eos_battery_t *out);

/** Mounts the file systems and opens the settings. Safe to call more than once. */
esp_err_t eos_init(void);
const char *eos_version(void);
/** The language the system was built for: "en" or "fr", for the texts of the apps */
const char *eos_language(void);
/** @return true when the running system supports apps built for @a abi */
bool eos_abi_supported(int abi);
void eos_info(eos_info_t *out);

/* ---- Settings (kept in NVS) ---- */

esp_err_t eos_config_get(const char *key, char *out, size_t size);
esp_err_t eos_config_set(const char *key, const char *value);
esp_err_t eos_config_erase(const char *key);

/* ---- Files ---- */

typedef struct {
    const char *path;           /* "/data" or "/sd" */
    const char *type;
    bool mounted;
} eos_mount_t;

size_t eos_fs_mounts(const eos_mount_t **out);
esp_err_t eos_fs_usage(const char *path, uint64_t *total, uint64_t *used);
esp_err_t eos_fs_sd_mount(void);
esp_err_t eos_fs_sd_unmount(void);
/** Makes @a path absolute, and resolves "." and "..". @return @a out, or NULL when it is too long */
char *eos_path_resolve(const char *path, char *out, size_t size);
const char *eos_path_cwd(void);

#ifdef __cplusplus
}
#endif
