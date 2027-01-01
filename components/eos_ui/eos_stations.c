#include "eos_stations.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static void trim(const char **start, const char **end)
{
    while (*start < *end && isspace((unsigned char)**start)) (*start)++;
    while (*end > *start && isspace((unsigned char)(*end)[-1])) (*end)--;
}

bool eos_station_parse(const char *line, eos_station_t *out)
{
    if (strncmp(line, "\xEF\xBB\xBF", 3) == 0) line += 3;      /* what some editors put at the start of a file */
    const char *start = line, *end = line + strlen(line);
    trim(&start, &end);
    if (start == end || *start == '#') return false;
    const char *bar = memchr(start, '|', end - start);
    const char *name = start, *name_end = bar ? bar : end, *url = bar ? bar + 1 : start, *url_end = end;
    const char *second = bar ? memchr(url, '|', end - url) : NULL, *image = end, *image_end = end;
    if (second) {
        url_end = second;
        image = second + 1;
    }
    trim(&image, &image_end);
    trim(&name, &name_end);
    trim(&url, &url_end);
    const size_t url_size = url_end - url;
    if (url_size >= sizeof(out->url)) return false;
    if (strncasecmp(url, "http://", 7) != 0 && strncasecmp(url, "https://", 8) != 0) return false;
    snprintf(out->url, sizeof(out->url), "%.*s", (int)url_size, url);
    const size_t image_size = image_end - image;
    out->image[0] = 0;
    if (image_size < sizeof(out->image) && (strncasecmp(image, "http://", 7) == 0 || strncasecmp(image, "https://", 8) == 0 || *image == '/')) {
        snprintf(out->image, sizeof(out->image), "%.*s", (int)image_size, image);
    }
    if (name == name_end) { name = url; name_end = url_end; }
    size_t size = name_end - name;
    if (size >= sizeof(out->name)) {
        size = sizeof(out->name) - 1;
        while (size > 0 && ((unsigned char)name[size] & 0xC0) == 0x80) size--;       /* not in the middle of a letter */
    }
    snprintf(out->name, sizeof(out->name), "%.*s", (int)size, name);
    return true;
}
