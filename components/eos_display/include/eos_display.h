#pragma once

#include <stdbool.h>
#include "esp_err.h"

/** Starts the board's display and LVGL. ESP_ERR_NOT_SUPPORTED on a board without one. */
esp_err_t eos_display_start(void);
/** LVGL is not thread-safe: hold this lock around every lv_* call made outside its own callbacks. Can be nested. */
void eos_display_lock(void);
void eos_display_unlock(void);
/** 0 to 100 %. Saved. */
esp_err_t eos_display_set_brightness(int percent);
int eos_display_brightness(void);
