/*
 * The store: apps published beside the firmware, one catalog for each board (tools/store.py), installed over the
 * network into /sd/bin, or /data/bin without a card. Apps run with all the rights of the system: the catalog is the
 * one of the project, over https, and every file is checked against its SHA-256.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "eos.h"

#define EOS_STORE_MOST 32

typedef struct {
    char id[32];                /* also the name of its file: small letters, figures, "-" and "_" */
    char name[48];
    char about[160];            /* in the language of the system, or else in English */
    char sha256[65];
    uint32_t size;
    char icon[8];               /* a symbol of the icon font, or empty */
    uint32_t color;             /* behind it, 0xRRGGBB */
} eos_store_app_t;

typedef enum { EOS_STORE_ABSENT, EOS_STORE_INSTALLED, EOS_STORE_OUTDATED } eos_store_state_t;

/** Where the catalog is: the setting "store", or else the one of the project for this board. Ends with "/". */
void eos_store_url(char *out, size_t size);
/** Keeps another address, for tests; NULL or "" goes back to the project's */
esp_err_t eos_store_set_url(const char *url);
/**
 * Receives the catalog. @param[out] apps room for EOS_STORE_MOST
 * @return ESP_ERR_NOT_FOUND when there is none for this board, ESP_ERR_NOT_SUPPORTED when its apps are for another
 *         version of EspOS, or as eos_http_get()
 */
esp_err_t eos_store_list(eos_store_app_t *apps, int *count);
/** @param path of the installed file, EOS_PATH_MAX bytes, or NULL */
eos_store_state_t eos_store_state(const eos_store_app_t *app, char *path);
/** Downloads the app and checks it; the one that was there stays until the new one is right. Takes seconds. */
esp_err_t eos_store_install(const eos_store_app_t *app);
esp_err_t eos_store_remove(const eos_store_app_t *app);
/**
 * The icon and the name that the store gave an app, kept beside it in "<name>.icon". @param path of the app
 * @return false when it has none
 */
bool eos_store_icon(const char *path, char icon[8], uint32_t *color, char name[48]);
/** Removes that file, as the app is */
void eos_store_forget_icon(const char *path);
