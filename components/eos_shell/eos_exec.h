#pragma once

/** Runs one line: commands and apps, with `|`, `<`, `>` and `>>`. @return the exit code */
int eos_exec(const char *line);
/** Runs an app that was found with eos_apps_find(), and reports failures. */
int eos_exec_elf(const char *path, int argc, char **argv);
