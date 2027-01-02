/* Host test of the spectrum of a sound. */
#include "eos_spectrum.h"

#include <math.h>
#include <stdio.h>

#define BANDS 16

static int s_failed;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

/* @return the loudest band */
static int tone(float hz, float volume, float *bands)
{
    int16_t samples[EOS_SPECTRUM_SAMPLES];
    for (int i = 0; i < EOS_SPECTRUM_SAMPLES; i++) samples[i] = (int16_t)(volume * 32767 * sinf(6.2831853f * hz * i / 44100));
    eos_spectrum(samples, 44100, bands, BANDS);
    int loudest = 0;
    for (int b = 1; b < BANDS; b++) {
        if (bands[b] > bands[loudest]) loudest = b;
    }
    return loudest;
}

int main(void)
{
    float low[BANDS], high[BANDS], quiet[BANDS], silent[BANDS];
    const int a = tone(200, 0.8f, low), b = tone(5000, 0.8f, high);
    check("a low note on the left", a < BANDS / 3);
    check("a high note on the right", b > BANDS * 2 / 3);
    check("loud is high", low[a] > 0.85f && high[b] > 0.85f);
    check("little elsewhere", low[BANDS - 1] < 0.4f && high[0] < 0.4f);
    tone(200, 0.08f, quiet);
    check("quieter is lower", quiet[a] < low[a] - 0.2f && quiet[a] > 0.3f);
    tone(200, 0, silent);
    int all = 1;
    for (int i = 0; i < BANDS; i++) all &= silent[i] == 0;
    check("silence is nothing", all);
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
