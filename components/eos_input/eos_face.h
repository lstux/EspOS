#pragma once
#include "eos_input.h"

/** Opens the I2C bus of the faces. */
esp_err_t eos_face_init(void);
/** Reads the face if it has news. Called every 10 ms by the input task. */
void eos_face_poll(void);
