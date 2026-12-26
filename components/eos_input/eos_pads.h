#pragma once
#include <stdint.h>

/** Where a gamepad is: on the board, or over Bluetooth */
enum { EOS_PADS_FACE, EOS_PADS_BLUETOOTH, EOS_PADS_COUNT };

/** The buttons that are down on that gamepad */
void eos_pads_set(int source, uint8_t state);
