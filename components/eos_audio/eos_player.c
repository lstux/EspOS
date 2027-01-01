/*
 * The player: one task that reads a file, decodes it and feeds the codec. MP3 by minimp3 (third_party), WAV as it is.
 * minimp3 needs about 16 KB of stack, which is why it doesn't run in the caller's task.
 */
#include "eos_player.h"
#include "eos_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include "minimp3.h"

#define STACK 28672
#define INPUT_SIZE 16384        /* several frames, the largest ones included */
#define WAV_FRAMES 512

static SemaphoreHandle_t s_control;     /* one play or stop at a time */
static volatile TaskHandle_t s_task;
static volatile bool s_stop, s_paused;
static volatile uint32_t s_played;      /* frames */
static volatile int s_duration;
static volatile uint32_t s_rate;
static volatile int s_channels;
static volatile esp_err_t s_error;
static char s_path[256];
static FILE *s_file;                    /* opened by the caller, closed by the task */

bool eos_player_accepts(const char *path)
{
    const size_t n = strlen(path);
    return n > 4 && (strcasecmp(path + n - 4, ".mp3") == 0 || strcasecmp(path + n - 4, ".wav") == 0);
}

/* Waits while paused, then plays. Opens the codec again when the rate changes. */
static esp_err_t output(const int16_t *stereo, size_t frames, uint32_t rate)
{
    while (s_paused && !s_stop) vTaskDelay(pdMS_TO_TICKS(50));
    if (s_stop) return ESP_OK;
    esp_err_t err = eos_audio_open(rate);
    if (err == ESP_OK) err = eos_audio_write(stereo, frames, 1000);
    if (err == ESP_OK) {
        s_rate = rate;
        s_played += frames;
    }
    return err;
}

/* Mono samples at the start of the buffer become pairs, from the end so that none is overwritten */
static void widen(int16_t *samples, int frames)
{
    for (int i = frames - 1; i >= 0; i--) samples[2 * i] = samples[2 * i + 1] = samples[i];
}

/* ---- WAV ---- */

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }

/* PCM, 16 bits, mono or stereo */
static esp_err_t play_wav(FILE *file)
{
    uint8_t header[12], chunk[8];
    uint32_t rate = 0;
    int channels = 0;
    long size = -1;
    if (fread(header, 1, sizeof(header), file) != sizeof(header) || memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    while (fread(chunk, 1, sizeof(chunk), file) == sizeof(chunk)) {
        const uint32_t length = le32(chunk + 4);
        long skip = (long)length + (length & 1);
        if (memcmp(chunk, "fmt ", 4) == 0 && length >= 16) {
            uint8_t fmt[16];
            if (fread(fmt, 1, sizeof(fmt), file) != sizeof(fmt)) break;
            skip -= sizeof(fmt);
            if (le16(fmt) == 1 && le16(fmt + 14) == 16) channels = le16(fmt + 2);
            rate = le32(fmt + 4);
        } else if (memcmp(chunk, "data", 4) == 0) {
            size = (long)length;
            break;
        }
        if (fseek(file, skip, SEEK_CUR) != 0) break;
    }
    if (size < 0 || !rate || (channels != 1 && channels != 2)) return ESP_ERR_INVALID_RESPONSE;
    s_channels = channels;
    s_duration = (int)(size / (channels * 2) / rate);
    int16_t *buffer = malloc(WAV_FRAMES * 2 * sizeof(int16_t));
    if (!buffer) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_OK;
    for (long left = size; left > 0 && !s_stop && err == ESP_OK;) {
        const long most = WAV_FRAMES * channels * 2, want = left < most ? left : most;
        const int frames = (int)fread(buffer, 1, want, file) / (channels * 2);
        if (frames <= 0) break;
        left -= (long)frames * channels * 2;
        if (channels == 1) widen(buffer, frames);
        err = output(buffer, frames, rate);
    }
    free(buffer);
    return err;
}

/* ---- MP3 ---- */

/* The tag at the start can hold a large picture: jump over it */
static long id3_size(FILE *file)
{
    uint8_t tag[10];
    long size = 0;
    if (fread(tag, 1, sizeof(tag), file) == sizeof(tag) && memcmp(tag, "ID3", 3) == 0) {
        size = 10 + ((long)(tag[6] & 0x7F) << 21 | (tag[7] & 0x7F) << 14 | (tag[8] & 0x7F) << 7 | (tag[9] & 0x7F));
        if (tag[5] & 0x10) size += 10;      /* it has a footer */
    }
    return size;
}

static esp_err_t play_mp3(FILE *file)
{
    fseek(file, 0, SEEK_END);
    const long total = ftell(file);
    fseek(file, 0, SEEK_SET);
    const long start = id3_size(file);
    if (fseek(file, start, SEEK_SET) != 0) return ESP_ERR_INVALID_RESPONSE;

    mp3dec_t *decoder = malloc(sizeof(*decoder));
    uint8_t *input = malloc(INPUT_SIZE);
    int16_t *samples = malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t));
    esp_err_t err = decoder && input && samples ? ESP_OK : ESP_ERR_NO_MEM;
    if (err == ESP_OK) mp3dec_init(decoder);
    size_t held = 0;
    bool end = false, any = false;
    while (err == ESP_OK && !s_stop) {
        if (!end && held < INPUT_SIZE / 2) {
            const size_t got = fread(input + held, 1, INPUT_SIZE - held, file);
            held += got;
            end = got == 0;
        }
        if (!held) break;
        mp3dec_frame_info_t info;
        const int frames = mp3dec_decode_frame(decoder, input, (int)held, samples, &info);
        if (info.frame_bytes <= 0) {
            if (end) break;
            held = 0;               /* no frame in all this: drop it and read on */
            continue;
        }
        held -= info.frame_bytes;
        memmove(input, input + info.frame_bytes, held);
        if (frames <= 0) continue;  /* a tag, or a frame that only fills the decoder */
        if (!any && info.bitrate_kbps > 0) s_duration = (int)((total - start) / (info.bitrate_kbps * 125L));
        any = true;
        s_channels = info.channels;
        if (info.channels == 1) widen(samples, frames);
        err = output(samples, frames, info.hz);
    }
    if (err == ESP_OK && !any && !s_stop) err = ESP_ERR_INVALID_RESPONSE;
    free(samples);
    free(input);
    free(decoder);
    return err;
}

/* ---- Task ---- */

static void player(void *arg)
{
    const size_t n = strlen(s_path);
    esp_err_t err = strcasecmp(s_path + n - 4, ".wav") == 0 ? play_wav(s_file) : play_mp3(s_file);
    fclose(s_file);
    if (err == ESP_OK && !s_stop && s_rate) {
        /* Let the last samples out before the codec stops */
        static const int16_t silence[WAV_FRAMES * 2];
        for (int i = 0; i < 4; i++) eos_audio_write(silence, WAV_FRAMES, 200);
    }
    eos_audio_close();
    s_error = err;
    s_task = NULL;
    vTaskDelete(NULL);
}

static void lock(void)
{
    if (!s_control) s_control = xSemaphoreCreateMutex();
    xSemaphoreTake(s_control, portMAX_DELAY);
}

static void stop_locked(void)
{
    s_stop = true;
    while (s_task) vTaskDelay(pdMS_TO_TICKS(10));
}

void eos_player_stop(void)
{
    lock();
    stop_locked();
    xSemaphoreGive(s_control);
}

esp_err_t eos_player_play(const char *path)
{
    if (!eos_audio_present() || !eos_player_accepts(path) || strlen(path) >= sizeof(s_path)) return ESP_ERR_NOT_SUPPORTED;
    lock();
    stop_locked();
    esp_err_t err = ESP_OK;
    s_file = fopen(path, "rb");
    if (!s_file) {
        err = ESP_ERR_NOT_FOUND;
    } else {
        strlcpy(s_path, path, sizeof(s_path));
        s_stop = s_paused = false;
        s_played = 0;
        s_duration = s_channels = 0;
        s_rate = 0;
        s_error = ESP_OK;
        TaskHandle_t task = NULL;
        /* The handle is set before the task can end and clear it */
        vTaskSuspendAll();
        if (xTaskCreate(player, "player", STACK, NULL, 5, &task) == pdPASS) s_task = task;
        else err = ESP_ERR_NO_MEM;
        xTaskResumeAll();
        if (err != ESP_OK) fclose(s_file);
    }
    xSemaphoreGive(s_control);
    return err;
}

void eos_player_pause(bool paused) { s_paused = paused; }

void eos_player_status(eos_player_status_t *out)
{
    out->playing = s_task != NULL;
    out->paused = out->playing && s_paused;
    out->rate = s_rate;
    out->channels = s_channels;
    out->seconds = s_rate ? (int)(s_played / s_rate) : 0;
    out->duration = s_duration;
    out->error = s_error;
    strlcpy(out->path, s_path, sizeof(out->path));
}
