#pragma once
#include "esp_err.h"
#include "lvgl.h"

/** A panel driver sets the colour format and the flush callback of @a display. */
esp_err_t eos_panel_ili9342_init(lv_display_t *display);
esp_err_t eos_panel_qemu_init(lv_display_t *display);
