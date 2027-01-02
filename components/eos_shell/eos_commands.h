#pragma once
#include "esp_err.h"
esp_err_t eos_commands_register(void);

/* eos_commands_system.c */
int cmd_gpio(int argc, char **argv);
int cmd_hostname(int argc, char **argv);
int cmd_ntp(int argc, char **argv);
int cmd_timezone(int argc, char **argv);

/* eos_commands_wget.c */
int cmd_wget(int argc, char **argv);

/* eos_commands_sound.c */
int cmd_sound(int argc, char **argv);
int cmd_store(int argc, char **argv);
int cmd_update(int argc, char **argv);

/* eos_commands_net.c */
int cmd_ping(int argc, char **argv);
int cmd_nmap(int argc, char **argv);
