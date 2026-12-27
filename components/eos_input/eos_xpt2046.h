#pragma once
#include <stdbool.h>
#include "esp_err.h"

esp_err_t eos_xpt2046_init(void);
/** Readings on 12 bits. @return false when nothing touches the screen */
bool eos_xpt2046_read(int *x, int *y);
