/*
 * Plays MP3, AAC (.aac, .m4a) and WAV files, and MP3 or AAC addresses (web radios, podcasts) in the background,
 * through eos_audio.h. One at a time.
 * The decoder runs in a task of the system: the caller only starts, pauses, stops and asks where it is.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool playing;           /* a file is open, paused or not */
    bool paused;
    bool buffering;         /* a stream: receiving before it can be heard */
    int seconds;            /* where it is, from the start */
    int duration;           /* 0 when not known. Approximate for an MP3 with a variable bit rate */
    uint32_t rate;
    int channels;
    bool ended;             /* the last one was played to its end */
    esp_err_t error;        /* how the last one ended: ESP_OK at its end or when stopped */
    char path[512];         /* the last file or address that was started, empty at first */
} eos_player_status_t;

/** True for what it plays: .mp3, .m4a, .aac, .wav, and http or https addresses */
bool eos_player_accepts(const char *path);

/**
 * Stops what plays, then starts this file.
 * @return ESP_ERR_NOT_FOUND when it can't be opened, ESP_ERR_NOT_SUPPORTED for another kind of file or without sound
 */
esp_err_t eos_player_play(const char *path);

/**
 * The same from about this many seconds in: MP3 and .m4a only, the others start at the beginning. An address is then
 * asked from there, not received up to there.
 */
esp_err_t eos_player_play_from(const char *path, int seconds);

/** Returns once nothing plays and the codec is closed. Does nothing when nothing plays. */
void eos_player_stop(void);

void eos_player_pause(bool paused);
void eos_player_status(eos_player_status_t *out);
/**
 * The last EOS_SPECTRUM_SAMPLES pairs of samples that were given to the codec, before the volume, for the pictures
 * that move with the sound. @return false while nothing is heard
 */
bool eos_player_samples(int16_t *stereo);

#ifdef __cplusplus
}
#endif
