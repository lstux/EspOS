/* sound: the volume, a test tone, and MP3 or WAV files through the codec of the board */
#include "sdkconfig.h"
#if CONFIG_EOS_AUDIO
#include "eos_commands.h"
#include "eos_audio.h"
#include "eos_player.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "eos_shell.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK_FRAMES 512

static const char *reason(esp_err_t err)
{
    switch (err) {
        case ESP_ERR_NOT_SUPPORTED: return "only MP3, AAC and WAV, at a rate that the codec does";
        case ESP_ERR_NOT_FOUND: return "the codec doesn't answer on the I2C bus";
        default: return esp_err_to_name(err);
    }
}

static int tone(int hz, int ms)
{
    const uint32_t rate = 44100;
    eos_player_stop();
    esp_err_t err = eos_audio_open(rate);
    if (err != ESP_OK) {
        printf("sound: %s\n", reason(err));
        return 1;
    }
    const int total = (int)((int64_t)rate * ms / 1000), fade = rate / 100;      /* 10 ms in and out: no click */
    int16_t buffer[CHUNK_FRAMES * 2];
    float phase = 0;
    const float step = 2.0f * (float)M_PI * hz / rate;
    for (int done = 0; done < total && !eos_shell_wants_stop();) {
        const int count = total - done < CHUNK_FRAMES ? total - done : CHUNK_FRAMES;
        for (int i = 0; i < count; i++, phase += step) {
            const int position = done + i;
            float gain = position < fade ? (float)position / fade : total - position < fade ? (float)(total - position) / fade : 1.0f;
            buffer[2 * i] = buffer[2 * i + 1] = (int16_t)(sinf(phase) * 12000 * gain);
        }
        err = eos_audio_write(buffer, count, 1000);
        if (err != ESP_OK) break;
        done += count;
    }
    memset(buffer, 0, sizeof(buffer));
    eos_audio_write(buffer, CHUNK_FRAMES, 200);          /* the end of the buffer is silence */
    eos_audio_close();
    if (err != ESP_OK) printf("sound: %s\n", reason(err));
    return err == ESP_OK ? 0 : 1;
}

/* In the background, by eos_player: this only waits for the end */
static int play(const char *path, int from)
{
    esp_err_t err = eos_player_play_from(path, from);
    if (err != ESP_OK) {
        printf("sound: %s\n", err == ESP_ERR_NOT_FOUND ? "cannot open the file" : err == ESP_ERR_NOT_SUPPORTED ? "only .mp3, .m4a, .aac and .wav files, or an http address" : esp_err_to_name(err));
        return 1;
    }
    eos_player_status_t status;
    bool told = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        eos_player_status(&status);
        if (!told && status.rate) {
            if (from) printf("from %d:%02d\n", status.seconds / 60, status.seconds % 60);
            if (status.duration) printf("%u Hz, %s, about %d:%02d. Ctrl+C or Esc to stop\n", (unsigned)status.rate, status.channels == 1 ? "mono" : "stereo",
                                        status.duration / 60, status.duration % 60);
            else printf("%u Hz, %s. Ctrl+C or Esc to stop\n", (unsigned)status.rate, status.channels == 1 ? "mono" : "stereo");
            told = true;
        }
        if (!status.playing) break;
        if (eos_shell_wants_stop()) eos_player_stop();
    }
    if (status.error == ESP_ERR_INVALID_RESPONSE) printf("sound: not a file that can be played (MP3, AAC, or 16-bit PCM WAV)\n");
    else if (status.error == ESP_FAIL) printf("sound: no answer, or connection lost\n");
    else if (status.error == ESP_ERR_NOT_FOUND) printf("sound: the server refused\n");
    else if (status.error != ESP_OK) printf("sound: %s\n", reason(status.error));
    return status.error == ESP_OK ? 0 : 1;
}

int cmd_sound(int argc, char **argv)
{
    const char *action = argc > 1 ? argv[1] : "status";
    if (strcmp(action, "status") == 0) {
        printf("Codec   %s\nVolume  %d %%\n", eos_audio_present() ? "ES8311" : "none", eos_audio_volume());
        return 0;
    }
    if (strcmp(action, "volume") == 0) {
        if (argc == 2) {
            printf("%d %%\n", eos_audio_volume());
            return 0;
        }
        if (argc == 3) return eos_audio_set_volume(atoi(argv[2])) == ESP_OK ? 0 : 1;
    } else if (strcmp(action, "tone") == 0 && argc <= 4) {
        const int hz = argc > 2 ? atoi(argv[2]) : 440, ms = argc > 3 ? atoi(argv[3]) : 1000;
        if (hz >= 50 && hz <= 15000 && ms > 0 && ms <= 60000) return tone(hz, ms);
    } else if (strcmp(action, "play") == 0 && (argc == 3 || argc == 4)) {
        return play(argv[2], argc == 4 ? atoi(argv[3]) : 0);
    }
    printf("usage: sound [status]\n"
           "       sound volume [0-100]\n"
           "       sound tone [hz] [ms]      a test tone, 440 Hz for 1 s by default\n"
           "       sound play <file|url> [seconds]\n"
           "                                 MP3, AAC, 16-bit PCM WAV, or an address, from there. Ctrl+C or Esc stops\n");
    return 2;
}
#endif
