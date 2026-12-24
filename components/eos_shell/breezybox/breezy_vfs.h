/* EspOS adapter: maps the path functions that the BreezyBox commands use to eos_core. */
#pragma once
#include "eos.h"

#define BREEZYBOX_MAX_PATH 128

#define breezybox_cwd() eos_path_cwd()

static inline char *breezybox_resolve_path(const char *path, char *out, size_t size)
{
    char *full = eos_path_resolve(path, out, size);
    if (!full && size) out[0] = '\0';   /* most commands don't check: "" is never found */
    return full;
}
