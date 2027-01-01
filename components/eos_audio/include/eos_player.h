/*
 * Plays MP3 and WAV files in the background, through eos_audio.h. One file at a time.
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
    int seconds;            /* played */
    int duration;           /* 0 when not known. Approximate for an MP3 with a variable bit rate */
    uint32_t rate;
    int channels;
    esp_err_t error;        /* how the last one ended: ESP_OK at its end or when stopped */
    char path[256];         /* the last file that was started, empty at first */
} eos_player_status_t;

/** True for the names that it plays: .mp3 and .wav */
bool eos_player_accepts(const char *path);

/**
 * Stops what plays, then starts this file.
 * @return ESP_ERR_NOT_FOUND when it can't be opened, ESP_ERR_NOT_SUPPORTED for another kind of file or without sound
 */
esp_err_t eos_player_play(const char *path);

/** Returns once nothing plays and the codec is closed. Does nothing when nothing plays. */
void eos_player_stop(void);

void eos_player_pause(bool paused);
void eos_player_status(eos_player_status_t *out);

#ifdef __cplusplus
}
#endif
