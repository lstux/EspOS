#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "lvgl.h"

/** A panel driver sets the colour format and the flush callback of @a display. */
esp_err_t eos_panel_lcd_init(lv_display_t *display);
esp_err_t eos_panel_qemu_init(lv_display_t *display);
esp_err_t eos_panel_dsi_init(lv_display_t *display);

/**
 * Shows pixels right away, without LVGL. Hold the display lock. The pixels are in the panel's own
 * byte order, see eos_panel_swapped, in memory that DMA can read. They can be reused on return.
 */
typedef void (*eos_panel_write_t)(const lv_area_t *area, const uint8_t *pixels);
extern eos_panel_write_t eos_panel_write;
/** eos_gfx_frame() of the panel, NULL when it has none */
extern esp_err_t (*eos_panel_frame)(const uint16_t *pixels, int columns, int rows);
/** Waits until the picture of eos_panel_frame() has been read. NULL with it */
extern void (*eos_panel_frame_wait)(void);
/** Waits until LVGL's buffer is no longer being sent */
extern void (*eos_panel_wait)(void);
/** True when the panel wants the high byte of each pixel first */
extern bool eos_panel_swapped;
