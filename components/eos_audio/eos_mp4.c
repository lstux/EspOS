#include "eos_mp4.h"

#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

/* The content of the first box of this type among those of @a data, from *at. NULL when there is none. */
static const uint8_t *find(const uint8_t *data, size_t size, const char *type, size_t *found, size_t *at)
{
    size_t position = at ? *at : 0;
    while (size - position >= 8) {
        const uint64_t length = be32(data + position);
        if (length < 8 || length > size - position) break;
        if (memcmp(data + position + 4, type, 4) == 0) {
            *found = (size_t)length - 8;
            if (at) *at = position + (size_t)length;
            return data + position + 8;
        }
        position += (size_t)length;
    }
    return NULL;
}

/* A descriptor of "esds": a tag, a length on 1 to 4 bytes, then its content. @return the content, or NULL */
static const uint8_t *descriptor(const uint8_t *data, size_t size, int tag, size_t *length)
{
    if (size < 2 || data[0] != tag) return NULL;
    size_t at = 1, n = 0;
    for (int i = 0; i < 4 && at < size; i++) {
        const uint8_t byte = data[at++];
        n = n << 7 | (byte & 0x7F);
        if (!(byte & 0x80)) break;
    }
    if (n > size - at) return NULL;
    *length = n;
    return data + at;
}

static bool read_config(const uint8_t *stsd, size_t size, eos_mp4_t *out)
{
    size_t entry_size, esds_size, n;
    if (size < 8) return false;
    const uint8_t *entry = find(stsd + 8, size - 8, "mp4a", &entry_size, NULL);
    if (!entry || entry_size < 28) return false;
    const uint8_t *esds = find(entry + 28, entry_size - 28, "esds", &esds_size, NULL);
    if (!esds || esds_size < 4) return false;
    const uint8_t *es = descriptor(esds + 4, esds_size - 4, 0x03, &n);
    if (!es || n < 3) return false;
    const uint8_t flags = es[2];
    size_t skip = 3;
    if (flags & 0x80) skip += 2;
    if (flags & 0x40) skip += skip < n ? 1 + es[skip] : 1;
    if (flags & 0x20) skip += 2;
    if (skip > n) return false;
    const uint8_t *config = descriptor(es + skip, n - skip, 0x04, &n);
    if (!config || n < 13) return false;
    const uint8_t *specific = descriptor(config + 13, n - 13, 0x05, &n);
    if (!specific || !n || n > sizeof(out->config)) return false;
    memcpy(out->config, specific, n);
    out->config_size = n;
    return true;
}

static bool read_track(const uint8_t *trak, size_t size, eos_mp4_t *out)
{
    size_t mdia_size, minf_size, stbl_size, n;
    const uint8_t *mdia = find(trak, size, "mdia", &mdia_size, NULL);
    if (!mdia) return false;
    const uint8_t *minf = find(mdia, mdia_size, "minf", &minf_size, NULL);
    const uint8_t *stbl = minf ? find(minf, minf_size, "stbl", &stbl_size, NULL) : NULL;
    if (!stbl) return false;
    const uint8_t *stsd = find(stbl, stbl_size, "stsd", &n, NULL);
    if (!stsd || !read_config(stsd, n, out)) return false;

    const uint8_t *stsz = find(stbl, stbl_size, "stsz", &n, NULL);
    if (!stsz || n < 12) return false;
    out->sample_size = be32(stsz + 4);
    out->samples = be32(stsz + 8);
    if (!out->sample_size && out->samples > (n - 12) / 4) return false;
    out->sizes = stsz + 12;

    const uint8_t *offsets = find(stbl, stbl_size, "stco", &n, NULL);
    out->large_offsets = !offsets;
    if (!offsets) offsets = find(stbl, stbl_size, "co64", &n, NULL);
    if (!offsets || n < 8) return false;
    out->chunks = be32(offsets + 4);
    if (out->chunks > (n - 8) / (out->large_offsets ? 8 : 4)) return false;
    out->offsets = offsets + 8;

    const uint8_t *stsc = find(stbl, stbl_size, "stsc", &n, NULL);
    if (!stsc || n < 8) return false;
    out->run_count = be32(stsc + 4);
    if (!out->run_count || out->run_count > (n - 8) / 12) return false;
    out->runs = stsc + 8;

    const uint8_t *mdhd = find(mdia, mdia_size, "mdhd", &n, NULL);
    if (mdhd && n >= 20 && mdhd[0] == 0 && be32(mdhd + 12)) out->seconds = be32(mdhd + 16) / be32(mdhd + 12);
    else if (mdhd && n >= 32 && mdhd[0] == 1 && be32(mdhd + 20)) out->seconds = (uint32_t)(be64(mdhd + 24) / be32(mdhd + 20));
    return out->samples && out->chunks;
}

bool eos_mp4_read(const uint8_t *moov, size_t size, eos_mp4_t *out)
{
    size_t at = 0, n;
    const uint8_t *trak;
    while ((trak = find(moov, size, "trak", &n, &at)) != NULL) {
        memset(out, 0, sizeof(*out));
        if (read_track(trak, n, out)) return true;
    }
    return false;
}

uint32_t eos_mp4_sample_size(const eos_mp4_t *mp4, uint32_t sample)
{
    return mp4->sample_size ? mp4->sample_size : be32(mp4->sizes + 4 * (size_t)sample);
}

uint64_t eos_mp4_chunk_offset(const eos_mp4_t *mp4, uint32_t chunk)
{
    return mp4->large_offsets ? be64(mp4->offsets + 8 * (size_t)chunk) : be32(mp4->offsets + 4 * (size_t)chunk);
}

uint32_t eos_mp4_chunk_samples(const eos_mp4_t *mp4, uint32_t chunk)
{
    /* Runs of chunks that hold as many: first chunk (from 1), frames in each, and a description index */
    uint32_t low = 0, high = mp4->run_count;
    while (high - low > 1) {
        const uint32_t middle = (low + high) / 2;
        if (be32(mp4->runs + 12 * (size_t)middle) <= chunk + 1) low = middle;
        else high = middle;
    }
    return be32(mp4->runs + 12 * (size_t)low + 4);
}
