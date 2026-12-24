#pragma once
#include "esp_err.h"

/** Registers the commands and starts the prompt on the board's console, in its own task. */
esp_err_t eos_shell_start(void);
