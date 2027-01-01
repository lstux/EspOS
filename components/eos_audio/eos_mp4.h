/*
 * What is needed to play the sound of an MP4 file (.m4a), from its "moov" box: the settings of the AAC decoder, and
 * where each frame is. Nothing else of the format. No hardware, for the tests.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t config[64];             /* AudioSpecificConfig, for the decoder */
    size_t config_size;
    uint32_t samples;               /* AAC frames */
    uint32_t sample_size;           /* of all of them, or 0: then the table */
    const uint8_t *sizes, *offsets, *runs;      /* stsz, stco or co64, stsc: in the moov that was read */
    uint32_t chunks, run_count;
    bool large_offsets;
    uint32_t seconds;
} eos_mp4_t;

/** @param moov the content of the box, without its header. It must stay. @return false without an AAC track, or damaged */
bool eos_mp4_read(const uint8_t *moov, size_t size, eos_mp4_t *out);
/** @param sample from 0 to samples - 1 */
uint32_t eos_mp4_sample_size(const eos_mp4_t *mp4, uint32_t sample);
/** Where a chunk starts in the file. @param chunk from 0 to chunks - 1 */
uint64_t eos_mp4_chunk_offset(const eos_mp4_t *mp4, uint32_t chunk);
/** How many frames it holds, one after another */
uint32_t eos_mp4_chunk_samples(const eos_mp4_t *mp4, uint32_t chunk);
