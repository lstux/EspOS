#pragma once
#include "esp_err.h"

/** Starts the web pages on port 80. They ask for the user "admin" and the EspOS password. */
esp_err_t eos_web_start(void);
