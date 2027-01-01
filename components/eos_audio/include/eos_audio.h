/*
 * Sound, for the boards with an ES8311 codec and a speaker (the ESP32-P4 ones).
 *
 *     if (eos_audio_open(44100) == ESP_OK) {
 *         eos_audio_write(samples, frames, 1000);     // 16-bit, left then right
 *         eos_audio_close();
 *     }
 *
 * One player at a time. The volume is shared, and kept for the next start.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** True when this firmware has the driver and the board has a codec */
bool eos_audio_present(void);

/**
 * Starts the codec, the I2S port and the amplifier for 16-bit stereo. Opening again with the same rate does nothing.
 * @param rate 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100 or 48000
 * @return ESP_ERR_NOT_SUPPORTED without a codec or for another rate, ESP_ERR_NOT_FOUND when the codec doesn't answer
 */
esp_err_t eos_audio_open(uint32_t rate);

/** Stops the amplifier and the codec. Does nothing when closed. */
void eos_audio_close(void);

/** @return the rate it was opened with, or 0 when it is closed */
uint32_t eos_audio_rate(void);

/**
 * Plays samples, and waits for room in the buffer.
 * @param frames pairs of 16-bit samples, left then right
 * @return ESP_ERR_INVALID_STATE when it is not open, ESP_ERR_TIMEOUT when the buffer stayed full
 */
esp_err_t eos_audio_write(const int16_t *stereo, size_t frames, uint32_t timeout_ms);

/** 0 to 100 */
int eos_audio_volume(void);
/** Applies it without keeping it: while a slider moves */
void eos_audio_preview_volume(int percent);
/** Applies it at once, and keeps it for the next start */
esp_err_t eos_audio_set_volume(int percent);

#ifdef __cplusplus
}
#endif
