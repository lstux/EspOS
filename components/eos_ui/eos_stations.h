/* The list of web radios: one "name | address" a line, without the interface, for the tests. */
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define EOS_STATION_NAME 48
#define EOS_STATION_URL 200
#define EOS_STATION_IMAGE 256

typedef struct { char name[EOS_STATION_NAME], url[EOS_STATION_URL], image[EOS_STATION_IMAGE]; } eos_station_t;

/**
 * Reads a line: "name | address", with "| picture" after it if there is one, or an address alone, which is then its name too. Empty lines and lines that begin
 * with "#" say nothing. @return false for those, and for what is not an http or https address or is too long.
 * The picture is an address or a file; one that is neither, or too long, is left out (image empty).
 */
bool eos_station_parse(const char *line, eos_station_t *out);
