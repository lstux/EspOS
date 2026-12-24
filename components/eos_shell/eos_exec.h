#pragma once
#include "esp_err.h"

/** Call before the first eos_exec(). */
esp_err_t eos_exec_init(void);
