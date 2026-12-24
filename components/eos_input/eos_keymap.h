#pragma once
#include "eos_input.h"

void eos_keymap_load(void);
/** The key for a byte from the keyboard or calculator face */
eos_key_t eos_keymap_translate(uint8_t code, eos_face_t face);
