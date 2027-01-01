#pragma once

#include <stdbool.h>
#include "esp_err.h"

/** Starts the board's display and LVGL. ESP_ERR_NOT_SUPPORTED on a board without one. */
esp_err_t eos_display_start(void);
/** LVGL is not thread-safe: hold this lock around every lv_* call made outside its own callbacks. Can be nested. */
void eos_display_lock(void);
void eos_display_unlock(void);
/** Applies it without keeping it: while a slider moves */
void eos_display_preview_brightness(int percent);
/** 0 to 100 %. Saved. */
esp_err_t eos_display_set_brightness(int percent);
int eos_display_brightness(void);
/** Some boards were sold with two different panels, that nothing tells apart. 1 or 2, or 0 when there is no choice. */
int eos_display_panel(void);
/** Saved. Takes effect at the next start. */
esp_err_t eos_display_set_panel(int panel);
/** Turns the image upside down, for a board mounted the other way round. Saved. ESP_ERR_NOT_SUPPORTED on the SPI displays. */
esp_err_t eos_display_set_flipped(bool flipped);
bool eos_display_flipped(void);
