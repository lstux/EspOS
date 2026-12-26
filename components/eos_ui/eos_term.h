/* A text terminal: keeps the last lines printed by the shell, and draws them in an LVGL object. */
#pragma once
#include "eos_input.h"
#include "lvgl.h"

#define EOS_TERM_LINE_HEIGHT 13       /* pixels */

esp_err_t eos_term_init(void);
/** The object that shows the text. It fills @a parent. */
lv_obj_t *eos_term_create(lv_obj_t *parent);
/** Prints UTF-8 text. Can be called from any task. */
void eos_term_write(const char *text, size_t len);
/** Moves the view: > 0 towards older lines. */
void eos_term_scroll(int lines);

/* ---- The shell of the screen ---- */

/** Starts the shell on first use. */
esp_err_t eos_term_shell_start(void);
void eos_term_shell_key(eos_key_t key);
/** Types and runs a command. */
void eos_term_shell_run(const char *line);
/** True while a command is reading the keys. */
bool eos_term_shell_waits(void);
