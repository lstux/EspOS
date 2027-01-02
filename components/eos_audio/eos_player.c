/*
 * The player: one task that reads a file or a stream, decodes it and feeds the codec. MP3 by minimp3, AAC (alone or
 * in an .m4a) by FAAD2, both in third_party; WAV as it is. The decoders need about 16 KB of stack, which is why they
 * don't run in the caller's task. The kind is told by the first bytes, not by the name: a stream has none to trust.
 * Code from FAAD2 is copyright (c) Nero AG, www.nero.com
 */
#include "eos_player.h"
#include "eos_audio.h"
#include "eos_mp4.h"
#include "eos_spectrum.h"
#include "neaacdec.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "freertos/idf_additions.h"
#include "freertos/stream_buffer.h"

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

#define STACK 65536     /* FAAD2 was measured to take 47 KB */
#define INPUT_SIZE 16384        /* several frames, the largest ones included */
#define MOST_MOOV (4 * 1024 * 1024)
#define AAC_SAMPLES 4096        /* a frame in stereo, with its upper band */
#define WAV_FRAMES 512
#define READER_STACK 8192
#define NET_BUFFER (192 * 1024)     /* 12 s of a 128 kbit/s stream */
#define NET_START (48 * 1024)       /* received before the sound starts, or starts again: 3 s */
#define NET_SILENCE_MS 15000        /* nothing for this long: the stream is lost */

static SemaphoreHandle_t s_control;     /* one play or stop at a time */
static volatile TaskHandle_t s_task;
static volatile bool s_stop, s_paused;
static volatile uint32_t s_played;      /* frames */
static volatile int s_duration;
static volatile uint32_t s_rate;
static volatile int s_channels;
static volatile esp_err_t s_error;
static volatile int s_base;             /* seconds skipped: where s_played counts from */
static int s_from;                      /* asked for, until the decoder has gone there */
static volatile bool s_ended;
static uint64_t s_offset;               /* the byte a stream is asked from */
/* What is heard, for eos_player_samples(). Read without a lock: a torn picture of a sound can't be told */
static int16_t s_heard[2 * EOS_SPECTRUM_SAMPLES];
static char s_path[512];     /* the addresses of podcasts can be long */
static FILE *s_file;                    /* opened by the caller, closed by the task */
/* A stream: a second task receives it, so that a slow moment of the network isn't heard */
static StreamBufferHandle_t s_net;
static volatile bool s_reading, s_buffering, s_quit_reader;
static volatile esp_err_t s_net_error;

static bool is_url(const char *path) { return strncasecmp(path, "http://", 7) == 0 || strncasecmp(path, "https://", 8) == 0; }

bool eos_player_accepts(const char *path)
{
    if (is_url(path)) return true;
    const char *dot = strrchr(path, '.');
    return dot && (strcasecmp(dot, ".mp3") == 0 || strcasecmp(dot, ".wav") == 0 || strcasecmp(dot, ".m4a") == 0 || strcasecmp(dot, ".aac") == 0);
}

static void hear(const int16_t *stereo, size_t frames)
{
    if (frames >= EOS_SPECTRUM_SAMPLES) {
        memcpy(s_heard, stereo + 2 * (frames - EOS_SPECTRUM_SAMPLES), sizeof(s_heard));
    } else {
        memmove(s_heard, s_heard + 2 * frames, sizeof(s_heard) - 4 * frames);
        memcpy(s_heard + 2 * (EOS_SPECTRUM_SAMPLES - frames), stereo, 4 * frames);
    }
}

bool eos_player_samples(int16_t *stereo)
{
    if (!s_task || s_paused || s_buffering || !s_rate) return false;
    memcpy(stereo, s_heard, sizeof(s_heard));
    return true;
}

/* Waits while paused, then plays. Opens the codec again when the rate changes. */
static esp_err_t output(const int16_t *stereo, size_t frames, uint32_t rate)
{
    while (s_paused && !s_stop) vTaskDelay(pdMS_TO_TICKS(50));
    if (s_stop) return ESP_OK;
    esp_err_t err = eos_audio_open(rate);
    if (err == ESP_OK) {
        hear(stereo, frames);
        err = eos_audio_write(stereo, frames, 1000);
    }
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

/* ---- Network ---- */

/* Follows redirections, and refuses what the decoder can't do */
static esp_err_t connect_stream(esp_http_client_handle_t client)
{
    for (int hop = 0; hop < 5 && !s_quit_reader; hop++) {
        if (esp_http_client_open(client, 0) != ESP_OK) return ESP_FAIL;
        if (esp_http_client_fetch_headers(client) < 0) return ESP_FAIL;
        const int status = esp_http_client_get_status_code(client);
        if (status == 200 || (status == 206 && s_offset)) return ESP_OK;
        if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) return ESP_ERR_NOT_FOUND;
        if (esp_http_client_set_redirection(client) != ESP_OK) return ESP_FAIL;
        esp_http_client_close(client);
    }
    return ESP_FAIL;
}

static esp_err_t on_header(esp_http_client_event_t *event)
{
    /* Playlists and streams cut in pieces (HLS) are not followed: said at once */
    if (event->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(event->header_key, "Content-Type") == 0
        && (strstr(event->header_value, "mpegurl") || strstr(event->header_value, "scpls"))) {
        s_net_error = ESP_ERR_NOT_SUPPORTED;
    }
    return ESP_OK;
}

static void reader(void *arg)
{
    const esp_http_client_config_t config = {
        .url = s_path, .user_agent = "EspOS", .timeout_ms = 5000, .buffer_size = 4096, .buffer_size_tx = 1024,
        .crt_bundle_attach = esp_crt_bundle_attach, .event_handler = on_header,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    char *data = malloc(4096);
    if (client && s_offset) {
        char range[32];
        snprintf(range, sizeof(range), "bytes=%llu-", (unsigned long long)s_offset);
        esp_http_client_set_header(client, "Range", range);
    }
    esp_err_t err = client && data ? connect_stream(client) : ESP_ERR_NO_MEM;
    /* A server that ignores the range sends it all: what comes before is dropped */
    uint64_t waste = err == ESP_OK && esp_http_client_get_status_code(client) == 200 ? s_offset : 0;
    if (err == ESP_OK && s_net_error != ESP_OK) err = s_net_error;
    int silent_ms = 0;
    while (err == ESP_OK && !s_quit_reader) {
        const int got = esp_http_client_read(client, data, 4096);
        if (got > 0) {
            silent_ms = 0;
            const int dropped = waste < (uint64_t)got ? (int)waste : got;
            waste -= dropped;
            for (int sent = dropped; sent < got && !s_quit_reader;) {
                sent += (int)xStreamBufferSend(s_net, data + sent, got - sent, pdMS_TO_TICKS(100));
            }
        } else if (esp_http_client_is_complete_data_received(client)) {
            break;                  /* a file rather than a live stream: this is its end */
        } else if (got == -ESP_ERR_HTTP_EAGAIN && (silent_ms += 5000) < NET_SILENCE_MS) {
            continue;
        } else {
            err = ESP_FAIL;
        }
    }
    if (client) esp_http_client_cleanup(client);
    free(data);
    if (!s_quit_reader) s_net_error = err;
    s_reading = false;
    vTaskDelete(NULL);
}

/* What the decoder reads from the network. Waits; 0 at the end of the stream. */
static size_t read_net(uint8_t *out, size_t size)
{
    if (xStreamBufferIsEmpty(s_net) && s_reading) s_buffering = true;
    while (s_buffering && s_reading && !s_stop && xStreamBufferBytesAvailable(s_net) < NET_START) vTaskDelay(pdMS_TO_TICKS(50));
    s_buffering = false;
    if (s_stop) return 0;
    return xStreamBufferReceive(s_net, out, size, pdMS_TO_TICKS(100));
}

static bool start_reader(uint64_t offset)
{
    s_offset = offset;
    s_net_error = ESP_OK;
    s_quit_reader = false;
    s_reading = s_buffering = true;
    if (xTaskCreate(reader, "radio", READER_STACK, NULL, 5, NULL) != pdPASS) s_reading = false;
    return s_reading;
}

static void stop_reader(void)
{
    s_quit_reader = true;
    while (s_reading) vTaskDelay(pdMS_TO_TICKS(20));
}

/* ---- Source: a file, or the network ---- */

typedef struct {
    FILE *file;                 /* NULL for a stream */
    uint8_t head[16];           /* read to tell the kind, then given back */
    size_t held, given;
    uint64_t position;          /* of what comes next, from the start */
} source_t;

/* @return what there is, up to @a size, waiting for it. 0 at the end, or when the user stops. */
static size_t source_read(source_t *source, uint8_t *out, size_t size)
{
    size_t got = 0;
    if (source->given < source->held) {
        got = source->held - source->given < size ? source->held - source->given : size;
        memcpy(out, source->head + source->given, got);
        source->given += got;
    } else if (source->file) {
        got = fread(out, 1, size, source->file);
    } else {
        /* A quiet moment of the network is not the end: only once the reader is done and all of it was taken */
        while (!got && !s_stop) {
            got = read_net(out, size);
            if (!got && !s_reading && xStreamBufferIsEmpty(s_net)) break;
        }
    }
    source->position += got;
    return got;
}

static bool source_exact(source_t *source, uint8_t *out, size_t size)
{
    while (size) {
        const size_t got = source_read(source, out, size);
        if (!got) return false;
        out += got;
        size -= got;
    }
    return true;
}

static bool source_skip(source_t *source, uint64_t size)
{
    uint8_t waste[512];
    while (size) {
        if (source->file && source->given >= source->held) {
            if (fseek(source->file, (long)size, SEEK_CUR) != 0) return false;
            source->position += size;
            return true;
        }
        const size_t got = source_read(source, waste, size < sizeof(waste) ? (size_t)size : sizeof(waste));
        if (!got) return false;
        size -= got;
    }
    return true;
}

/* Puts back the bytes that were just read, at most the size of head */
static void source_unread(source_t *source, const uint8_t *bytes, size_t size)
{
    uint8_t keep[sizeof(source->head)];
    size_t rest = source->held - source->given;
    if (rest > sizeof(source->head) - size) rest = sizeof(source->head) - size;
    memcpy(keep, source->head + source->given, rest);
    memcpy(source->head, bytes, size);
    memcpy(source->head + size, keep, rest);
    source->held = size + rest;
    source->given = 0;
    source->position -= size;
}

/* Goes to this byte, anywhere: a stream is asked again from there */
static bool source_jump(source_t *source, uint64_t offset)
{
    if (source->file) {
        if (fseek(source->file, (long)offset, SEEK_SET) != 0) return false;
    } else if (offset >= source->position && offset - source->position < NET_BUFFER) {
        return source_skip(source, offset - source->position);
    } else {
        stop_reader();
        xStreamBufferReset(s_net);
        if (!start_reader(offset)) return false;
    }
    source->held = source->given = 0;
    source->position = offset;
    return true;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* ---- MP3 ---- */

/* @param total of the file, or 0 for a stream: the duration is then unknown */
static esp_err_t play_mp3(source_t *source, long total)
{
    mp3dec_t *decoder = malloc(sizeof(*decoder));
    uint8_t *input = malloc(INPUT_SIZE);
    int16_t *samples = malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t));
    esp_err_t err = decoder && input && samples ? ESP_OK : ESP_ERR_NO_MEM;
    if (err == ESP_OK) mp3dec_init(decoder);
    const long start = (long)source->position;
    size_t held = 0;
    bool end = false, any = false;
    while (err == ESP_OK && !s_stop) {
        if (!end && held < INPUT_SIZE / 2) {
            const size_t got = source_read(source, input + held, INPUT_SIZE - held);
            held += got;
            end = got == 0;
            if (!end && held < 2048) continue;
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
        if (s_from && info.bitrate_kbps > 0) {
            const int from = s_from;
            s_from = 0;
            if (source_jump(source, (uint64_t)start + (uint64_t)from * info.bitrate_kbps * 125)) {
                s_base = from;
                mp3dec_init(decoder);
                held = 0;
                end = false;
                continue;
            }
        }
        if (total && !any && info.bitrate_kbps > 0) s_duration = (int)((total - start) / (info.bitrate_kbps * 125L));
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

/* ---- AAC ---- */

static NeAACDecHandle aac_open(void)
{
    NeAACDecHandle decoder = NeAACDecOpen();
    if (!decoder) return NULL;
    NeAACDecConfigurationPtr config = NeAACDecGetCurrentConfiguration(decoder);
    config->outputFormat = FAAD_FMT_16BIT;
    config->downMatrix = 1;         /* surround becomes two channels */
    NeAACDecSetConfiguration(decoder, config);
    return decoder;
}

/* Plays what the decoder gave. @param stereo room for AAC_SAMPLES */
static esp_err_t aac_output(const int16_t *pcm, const NeAACDecFrameInfo *info, int16_t *stereo, bool *any)
{
    if (!info->samples || !info->channels || info->channels > 2) return ESP_OK;
    const int frames = (int)(info->samples / info->channels);
    if (frames * 2 > AAC_SAMPLES) return ESP_OK;
    memcpy(stereo, pcm, info->samples * sizeof(int16_t));
    if (info->channels == 1) widen(stereo, frames);
    s_channels = info->channels;
    *any = true;
    return output(stereo, frames, info->samplerate);
}

/* AAC frames one after another, each with its header (ADTS): web radios, and .aac files */
static esp_err_t play_adts(source_t *source)
{
    NeAACDecHandle decoder = aac_open();
    uint8_t *input = malloc(INPUT_SIZE);
    int16_t *stereo = malloc(AAC_SAMPLES * sizeof(int16_t));
    esp_err_t err = decoder && input && stereo ? ESP_OK : ESP_ERR_NO_MEM;
    size_t held = 0;
    bool end = false, any = false, ready = false;
    while (err == ESP_OK && !s_stop) {
        while (!end && held < INPUT_SIZE / 2) {
            const size_t got = source_read(source, input + held, INPUT_SIZE - held);
            held += got;
            end = got == 0;
        }
        /* The next header: 12 bits set, then the two layer bits clear */
        size_t at = 0;
        while (at + 7 <= held && !(input[at] == 0xFF && (input[at + 1] & 0xF6) == 0xF0)) at++;
        if (at) {
            held -= at;
            memmove(input, input + at, held);
            continue;
        }
        if (held < 7) break;
        const size_t length = (size_t)(input[3] & 3) << 11 | input[4] << 3 | input[5] >> 5;
        if (length < 7) {
            held--;
            memmove(input, input + 1, held);
            continue;
        }
        if (length > held) break;           /* cut at the end */
        if (!ready) {
            unsigned long rate;
            unsigned char channels;
            ready = NeAACDecInit(decoder, input, held, &rate, &channels) >= 0;
            if (!ready) err = ESP_ERR_INVALID_RESPONSE;
        }
        if (ready) {
            NeAACDecFrameInfo info;
            const int16_t *pcm = NeAACDecDecode(decoder, &info, input, length);
            if (!info.error && pcm) err = aac_output(pcm, &info, stereo, &any);
        }
        held -= length;
        memmove(input, input + length, held);
    }
    if (err == ESP_OK && !any && !s_stop) err = ESP_ERR_INVALID_RESPONSE;
    free(stereo);
    free(input);
    if (decoder) NeAACDecClose(decoder);
    return err;
}

/* The frames, where the index in @a mp4 says they are */
static esp_err_t play_frames(source_t *source, const eos_mp4_t *mp4)
{
    NeAACDecHandle decoder = aac_open();
    uint8_t *input = malloc(INPUT_SIZE);
    int16_t *stereo = malloc(AAC_SAMPLES * sizeof(int16_t));
    esp_err_t err = decoder && input && stereo ? ESP_OK : ESP_ERR_NO_MEM;
    unsigned long rate;
    unsigned char channels;
    if (err == ESP_OK && NeAACDecInit2(decoder, (unsigned char *)mp4->config, mp4->config_size, &rate, &channels) != 0) err = ESP_ERR_INVALID_RESPONSE;
    s_duration = (int)mp4->seconds;
    uint32_t sample = 0, chunk = 0, skipped = 0;       /* frames of the first chunk that are passed over */
    bool any = false;
    if (s_from && s_from < s_duration && err == ESP_OK) {
        /* The frame of this moment, as they all last the same time: its chunk, then the sizes of those before it */
        const uint32_t target = (uint32_t)((uint64_t)mp4->samples * s_from / s_duration);
        while (chunk + 1 < mp4->chunks && sample + eos_mp4_chunk_samples(mp4, chunk) <= target) sample += eos_mp4_chunk_samples(mp4, chunk++);
        uint64_t offset = eos_mp4_chunk_offset(mp4, chunk);
        for (; sample < target && skipped < eos_mp4_chunk_samples(mp4, chunk); skipped++) offset += eos_mp4_sample_size(mp4, sample++);
        if (source_jump(source, offset)) s_base = (int)((uint64_t)sample * s_duration / mp4->samples);
        else err = ESP_FAIL;
    }
    for (; chunk < mp4->chunks && err == ESP_OK && !s_stop; chunk++) {
        if (!skipped) {
            const uint64_t offset = eos_mp4_chunk_offset(mp4, chunk);
            if (offset < source->position || !source_skip(source, offset - source->position)) break;
        }
        uint32_t left = eos_mp4_chunk_samples(mp4, chunk) - skipped;
        for (skipped = 0; left && sample < mp4->samples && err == ESP_OK && !s_stop; left--, sample++) {
            const uint32_t size = eos_mp4_sample_size(mp4, sample);
            if (size > INPUT_SIZE || !source_exact(source, input, size)) {
                chunk = mp4->chunks - 1;        /* cut short: no more */
                break;
            }
            NeAACDecFrameInfo info;
            const int16_t *pcm = size ? NeAACDecDecode(decoder, &info, input, size) : NULL;
            if (pcm && !info.error) err = aac_output(pcm, &info, stereo, &any);
        }
    }
    if (err == ESP_OK && !any && !s_stop) err = ESP_ERR_INVALID_RESPONSE;
    free(stereo);
    free(input);
    if (decoder) NeAACDecClose(decoder);
    return err;
}

/*
 * An .m4a: boxes one after another. The index ("moov") has to come before the sound ("mdat"), as it does in files
 * made to be played while they download; a file can also be read again from the index, a stream can't.
 */
static esp_err_t play_mp4(source_t *source)
{
    uint8_t *moov = NULL;
    size_t moov_size = 0;
    uint64_t sound = 0;             /* where mdat was, when it came first */
    uint8_t header[16];
    while (!moov && !s_stop && source_exact(source, header, 8)) {
        uint64_t size = be32(header), head = 8;
        if (size == 1) {
            if (!source_exact(source, header + 8, 8)) break;
            size = (uint64_t)be32(header + 8) << 32 | be32(header + 12);
            head = 16;
        }
        if (size < head) break;
        if (memcmp(header + 4, "moov", 4) == 0) {
            if (size - head > MOST_MOOV) break;
            moov_size = (size_t)(size - head);
            moov = heap_caps_malloc(moov_size, MALLOC_CAP_SPIRAM);
            if (!moov) return ESP_ERR_NO_MEM;
            if (!source_exact(source, moov, moov_size)) {
                free(moov);
                return s_stop ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
            }
        } else {
            if (memcmp(header + 4, "mdat", 4) == 0) {
                if (!source->file) break;
                sound = source->position;
            }
            if (!source_skip(source, size - head)) break;
        }
    }
    eos_mp4_t *mp4 = malloc(sizeof(*mp4));
    esp_err_t err = s_stop ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
    if (moov && mp4 && eos_mp4_read(moov, moov_size, mp4)) {
        err = ESP_OK;
        if (sound && (fseek(source->file, (long)sound, SEEK_SET) != 0)) err = ESP_ERR_INVALID_RESPONSE;
        if (sound) source->position = sound;
        if (err == ESP_OK) err = play_frames(source, mp4);
    }
    free(mp4);
    free(moov);
    return err;
}

/* ---- Which one ---- */

/* MP3, AAC or MP4, from a file or a stream */
static esp_err_t play_compressed(FILE *file)
{
    long total = 0;
    if (file) {
        fseek(file, 0, SEEK_END);
        total = ftell(file);
        fseek(file, 0, SEEK_SET);
    }
    source_t source = { .file = file };
    uint8_t start[10];
    if (!source_exact(&source, start, sizeof(start))) return s_stop ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
    /* The tag of an MP3 or AAC file can hold a large picture: jumps over it */
    for (int tags = 0; tags < 4 && memcmp(start, "ID3", 3) == 0; tags++) {
        uint64_t size = (uint64_t)(start[6] & 0x7F) << 21 | (start[7] & 0x7F) << 14 | (start[8] & 0x7F) << 7 | (start[9] & 0x7F);
        if (start[5] & 0x10) size += 10;        /* it has a footer */
        if (!source_skip(&source, size) || !source_exact(&source, start, sizeof(start))) return ESP_ERR_INVALID_RESPONSE;
    }
    source_unread(&source, start, sizeof(start));
    if (memcmp(start + 4, "ftyp", 4) == 0) return play_mp4(&source);
    if (start[0] == 0xFF && (start[1] & 0xF6) == 0xF0) return play_adts(&source);
    /* A radio can be joined in the middle of a frame: the name of the address then helps */
    if (!file && (strstr(s_path, ".aac") || strstr(s_path, "aac-") || strstr(s_path, "/aac"))) return play_adts(&source);
    return play_mp3(&source, total);
}

/* ---- Task ---- */

static esp_err_t play_stream(void)
{
    s_net = xStreamBufferCreateWithCaps(NET_BUFFER, 1, MALLOC_CAP_SPIRAM);
    if (!s_net) return ESP_ERR_NO_MEM;
    esp_err_t err = ESP_ERR_NO_MEM;
    if (start_reader(0)) err = play_compressed(NULL);
    stop_reader();
    vStreamBufferDeleteWithCaps(s_net);
    s_net = NULL;
    s_buffering = false;
    return err;
}

static void player(void *arg)
{
    const size_t n = strlen(s_path);
    esp_err_t err;
    if (!s_file) err = play_stream();
    else err = n > 4 && strcasecmp(s_path + n - 4, ".wav") == 0 ? play_wav(s_file) : play_compressed(s_file);
    if (s_net_error != ESP_OK && !s_file && !s_stop) err = s_net_error;
    if (s_file) fclose(s_file);
    if (err == ESP_OK && !s_stop && s_rate) {
        /* Let the last samples out before the codec stops */
        static const int16_t silence[WAV_FRAMES * 2];
        for (int i = 0; i < 4; i++) eos_audio_write(silence, WAV_FRAMES, 200);
    }
    eos_audio_close();
    s_error = err;
    s_ended = err == ESP_OK && !s_stop;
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

esp_err_t eos_player_play(const char *path) { return eos_player_play_from(path, 0); }

esp_err_t eos_player_play_from(const char *path, int seconds)
{
    if (!eos_audio_present() || !eos_player_accepts(path) || strlen(path) >= sizeof(s_path)) return ESP_ERR_NOT_SUPPORTED;
    lock();
    stop_locked();
    esp_err_t err = ESP_OK;
    const bool url = is_url(path);
    s_file = url ? NULL : fopen(path, "rb");
    if (!url && !s_file) {
        err = ESP_ERR_NOT_FOUND;
    } else {
        strlcpy(s_path, path, sizeof(s_path));
        s_stop = s_paused = false;
        s_played = 0;
        s_base = 0;
        s_from = seconds > 0 ? seconds : 0;
        s_ended = false;
        s_duration = s_channels = 0;
        s_rate = 0;
        s_error = ESP_OK;
        TaskHandle_t task = NULL;
        /* The handle is set before the task can end and clear it */
        vTaskSuspendAll();
        if (xTaskCreate(player, "player", STACK, NULL, 5, &task) == pdPASS) s_task = task;
        else err = ESP_ERR_NO_MEM;
        xTaskResumeAll();
        if (err != ESP_OK && s_file) fclose(s_file);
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
    out->buffering = out->playing && s_buffering;
    out->seconds = s_rate ? s_base + (int)(s_played / s_rate) : 0;
    out->ended = !out->playing && s_ended;
    out->duration = s_duration;
    out->error = s_error;
    strlcpy(out->path, s_path, sizeof(out->path));
}
