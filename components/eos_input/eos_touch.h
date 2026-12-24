#pragma once
#include "esp_err.h"

/** Does nothing on a board without a touch screen. */
esp_err_t eos_touch_init(void);
/** Reads the touch screen, and turns gestures into keys while an app has the keys. */
void eos_touch_poll(void);
