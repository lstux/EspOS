#pragma once
#include "esp_err.h"

/** What the system is starting, for the screen of the start */
typedef enum { EOS_BOOT_APPS, EOS_BOOT_WIFI, EOS_BOOT_SERVICES, EOS_BOOT_INTERFACE } eos_boot_step_t;

/**
 * Lights the display with the name of the system, then adds a line for each step, ticking the one before. Gone once
 * eos_ui_start() has built the interface. Call after eos_init(); does nothing without a display.
 */
void eos_ui_boot(eos_boot_step_t step);
/** Removes that screen: done by eos_ui_start() */
void eos_ui_boot_end(void);

/** Shows the graphical interface on the board's display. Call after eos_shell_start(). */
esp_err_t eos_ui_start(void);
