#pragma once
#include <stddef.h>
#include <stdint.h>

/** LVGL's drawing buffer, in memory that DMA can read. Free to use while holding the display lock, after eos_panel_wait(). */
uint8_t *eos_display_buffer(size_t *size);
