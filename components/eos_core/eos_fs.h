#pragma once
#include "esp_err.h"

esp_err_t eos_fs_init(void);
/** @return the entry of the mount point @a path, or -1. Unmounted ones don't count. */
int eos_fs_find_mount(const char *path);
