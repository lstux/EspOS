#pragma once
#include "esp_err.h"

/** Registers the commands and starts the shell on the USB console. */
esp_err_t eos_shell_start(void);
/**
 * Runs a line in the calling task, with its stdin and stdout. Waits for the end of any command of another
 * shell. ELF apps run in the caller's stack: give it EOS_SHELL_STACK bytes.
 */
int eos_exec(const char *line);
#define EOS_SHELL_STACK 10240
