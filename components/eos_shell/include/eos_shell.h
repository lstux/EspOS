#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/** Registers the commands and starts the shell on the USB console. */
esp_err_t eos_shell_start(void);
/**
 * Runs a line in the calling task, with its stdin and stdout. Waits for the end of any command of another
 * shell. ELF apps run in the caller's stack: give it EOS_SHELL_STACK bytes.
 */
int eos_exec(const char *line);
#define EOS_SHELL_STACK 10240

/**
 * For a long command: did the user press Ctrl+C or Esc in the shell that runs it? Forgets the other keys typed
 * meanwhile. Always false in a task that isn't a shell.
 */
bool eos_shell_wants_stop(void);
/** How to know it for the shell on the screen */
void eos_shell_on_stop(TaskHandle_t shell, bool (*wants_stop)(void));
