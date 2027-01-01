/* Host test of the reading of .m4a files. With a file as argument, prints what it finds and checks its frames. */
#include "eos_mp4.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failed;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

/* Builds boxes: each one takes the room of its header, filled when it is closed */
static uint8_t s_data[4096];
static size_t s_size;
static void put(const void *bytes, size_t n) { memcpy(s_data + s_size, bytes, n); s_size += n; }
static void put32(uint32_t v) { const uint8_t b[] = { v >> 24, v >> 16, v >> 8, v }; put(b, 4); }
static size_t open_box(const char *type) { const size_t at = s_size; put32(0); put(type, 4); return at; }
static void close_box(size_t at) { const size_t end = s_size; s_size = at; put32(end - at); s_size = end; }

static void build(void)
{
    s_size = 0;
    const size_t trak = open_box("trak"), mdia = open_box("mdia"), mdhd = open_box("mdhd");
    put32(0); put32(0); put32(0); put32(1000); put32(65000); put32(0);
    close_box(mdhd);
    const size_t minf = open_box("minf"), stbl = open_box("stbl"), stsd = open_box("stsd");
    put32(0); put32(1);
    const size_t mp4a = open_box("mp4a");
    const uint8_t zeros[28] = { 0 };
    put(zeros, 28);
    const size_t esds = open_box("esds");
    put32(0);
    const uint8_t es[] = { 0x03, 0x80, 0x80, 0x80, 0x19, 0, 1, 0, 0x04, 0x80, 0x80, 0x80, 0x11, 0x40, 0x15, 0, 0, 0, 0, 1, 0x77, 0, 0, 1, 0x77, 0, 0x05, 2, 0x11, 0x90 };
    put(es, sizeof(es));
    close_box(esds); close_box(mp4a); close_box(stsd);
    const size_t stsz = open_box("stsz"); put32(0); put32(0); put32(5); for (int i = 0; i < 5; i++) put32(100 + i); close_box(stsz);
    const size_t stco = open_box("stco"); put32(0); put32(3); put32(1000); put32(2000); put32(3000); close_box(stco);
    const size_t stsc = open_box("stsc"); put32(0); put32(2); put32(1); put32(2); put32(1); put32(3); put32(1); put32(1); close_box(stsc);
    close_box(stbl); close_box(minf); close_box(mdia); close_box(trak);
}

static int file_test(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 1;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *data = malloc(size);
    if (fread(data, 1, size, f) != (size_t)size) return 1;
    fclose(f);
    for (long at = 0; at + 8 <= size;) {
        const uint32_t n = (uint32_t)data[at] << 24 | data[at + 1] << 16 | data[at + 2] << 8 | data[at + 3];
        if (!memcmp(data + at + 4, "moov", 4) && at + (long)n <= size) {
            eos_mp4_t m;
            if (!eos_mp4_read(data + at + 8, n - 8, &m)) { printf("no AAC track\n"); free(data); return 1; }
            uint32_t sample = 0;
            uint64_t end = 0;
            for (uint32_t c = 0; c < m.chunks; c++) {
                uint64_t offset = eos_mp4_chunk_offset(&m, c);
                for (uint32_t i = eos_mp4_chunk_samples(&m, c); i && sample < m.samples; i--) offset += eos_mp4_sample_size(&m, sample++);
                end = offset;
            }
            printf("config %02x%02x, %u s, %u frames in %u chunks, %u read, last one ends at %llu of %ld\n", m.config[0], m.config[1],
                   m.seconds, m.samples, m.chunks, sample, (unsigned long long)end, size);
            const int bad = sample != m.samples;
            free(data);
            return bad;
        }
        if (n < 8) break;
        at += n;
    }
    printf("no moov\n");
    free(data);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc > 1) return file_test(argv[1]);
    eos_mp4_t m;
    build();
    check("reads", eos_mp4_read(s_data, s_size, &m));
    check("config", m.config_size == 2 && m.config[0] == 0x11 && m.config[1] == 0x90);
    check("duration", m.seconds == 65);
    check("frames", m.samples == 5 && m.chunks == 3);
    check("sizes", eos_mp4_sample_size(&m, 0) == 100 && eos_mp4_sample_size(&m, 4) == 104);
    check("offsets", eos_mp4_chunk_offset(&m, 0) == 1000 && eos_mp4_chunk_offset(&m, 2) == 3000);
    check("frames of the chunks", eos_mp4_chunk_samples(&m, 0) == 2 && eos_mp4_chunk_samples(&m, 1) == 2 && eos_mp4_chunk_samples(&m, 2) == 1);
    for (size_t n = 0; n < s_size; n++) {
        uint8_t *cut = malloc(n ? n : 1);
        memcpy(cut, s_data, n);
        eos_mp4_read(cut, n, &m);       /* cut anywhere: no overflow */
        free(cut);
    }
    for (size_t i = 0; i < s_size; i++) {
        const uint8_t keep = s_data[i];
        s_data[i] = 0xFF;
        eos_mp4_read(s_data, s_size, &m);       /* any byte damaged: no overflow */
        s_data[i] = keep;
    }
    check("damaged: no crash", 1);
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
