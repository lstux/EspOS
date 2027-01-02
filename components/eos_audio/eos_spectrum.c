#include "eos_spectrum.h"

#include <math.h>

#define N EOS_SPECTRUM_SAMPLES
#define LOWEST 60.0f            /* Hz */
#define HIGHEST 16000.0f
#define FLOOR_DB 60.0f
#define PI_F 3.14159265f

/* In place, the length a power of two */
static void fft(float *re, float *im)
{
    for (int i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j |= bit;
        if (i < j) {
            const float r = re[i], m = im[i];
            re[i] = re[j];
            im[i] = im[j];
            re[j] = r;
            im[j] = m;
        }
    }
    for (int length = 2; length <= N; length <<= 1) {
        const float step_r = cosf(-2 * PI_F / length), step_i = sinf(-2 * PI_F / length);
        for (int from = 0; from < N; from += length) {
            float wr = 1, wi = 0;
            for (int k = 0; k < length / 2; k++) {
                const int a = from + k, b = a + length / 2;
                const float r = re[b] * wr - im[b] * wi, m = re[b] * wi + im[b] * wr;
                re[b] = re[a] - r;
                im[b] = im[a] - m;
                re[a] += r;
                im[a] += m;
                const float next = wr * step_r - wi * step_i;
                wi = wr * step_i + wi * step_r;
                wr = next;
            }
        }
    }
}

void eos_spectrum(const int16_t *samples, uint32_t rate, float *bands, int count)
{
    static float re[N], im[N];          /* one caller: the interface */
    for (int i = 0; i < N; i++) {
        /* Hann's window: the sound is cut out of a longer one */
        re[i] = samples[i] / 32768.0f * (0.5f - 0.5f * cosf(2 * PI_F * i / (N - 1)));
        im[i] = 0;
    }
    fft(re, im);
    const float top = rate / 2.0f < HIGHEST ? rate / 2.0f : HIGHEST, ratio = top / LOWEST;
    int from = 1;
    for (int b = 0; b < count; b++) {
        int to = (int)(LOWEST * powf(ratio, (float)(b + 1) / count) * N / rate);
        if (to <= from) to = from + 1;      /* the low bands are narrower than the analysis */
        if (to > N / 2) to = N / 2;
        float most = 0;
        for (int k = from < N / 2 ? from : N / 2 - 1; k < to; k++) {
            const float power = re[k] * re[k] + im[k] * im[k];
            if (power > most) most = power;
        }
        /* A full scale sine gives N / 4 in its bin, with this window. High sounds carry less: helped a little */
        const float db = 10 * log10f(most / ((N / 4.0f) * (N / 4.0f)) + 1e-12f) + 12.0f * b / count;
        const float level = 1 + db / FLOOR_DB;
        bands[b] = level < 0 ? 0 : level > 1 ? 1 : level;
        from = to;
    }
}
