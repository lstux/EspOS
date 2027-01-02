#pragma once
#include <stdbool.h>
#include "esp_err.h"

/** Capacitive touch screen of the Guition boards, on the board's I2C bus */
esp_err_t eos_gt911_init(void);
/** @return true when a finger is on the panel, with its position in the panel's own direction */
bool eos_gt911_read(int *x, int *y);
/** The second finger, as of the last eos_gt911_read() */
bool eos_gt911_second(int *x, int *y);
