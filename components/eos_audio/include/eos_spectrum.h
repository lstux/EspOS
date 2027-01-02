/* The strength of a sound by frequency, for the pictures that move with it. No hardware, for the tests. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EOS_SPECTRUM_SAMPLES 512

/**
 * Cuts the sound in @a count bands, from the low to the high ones, each about the same number of notes wide.
 * @param samples EOS_SPECTRUM_SAMPLES of one channel
 * @param[out] bands 0 (silence) to 1 (as loud as can be), on a scale of decibels
 */
void eos_spectrum(const int16_t *samples, uint32_t rate, float *bands, int count);

#ifdef __cplusplus
}
#endif
