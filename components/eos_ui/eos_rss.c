#include "eos_rss.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { TEXT, TAG, CDATA, COMMENT };

static size_t utf8(uint32_t c, char *out)
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xC0 | c >> 6); out[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) {
        out[0] = (char)(0xE0 | c >> 12); out[1] = (char)(0x80 | (c >> 6 & 0x3F)); out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (c >> 18 & 7)); out[1] = (char)(0x80 | (c >> 12 & 0x3F));
    out[2] = (char)(0x80 | (c >> 6 & 0x3F)); out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

/* Copies @a size bytes, entities decoded, spaces around removed, cut between letters when too long */
static void copy(char *out, size_t room, const char *in, size_t size)
{
    static const struct { const char *name; char letter; } named[] = { { "amp;", '&' }, { "lt;", '<' }, { "gt;", '>' }, { "quot;", '"' }, { "apos;", '\'' } };
    const char *end = in + size;
    while (in < end && isspace((unsigned char)*in)) in++;
    while (end > in && isspace((unsigned char)end[-1])) end--;
    size_t n = 0;
    while (in < end) {
        char letter[4] = { *in };
        size_t length = 1, used = 1;
        if (*in == '&') {
            for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
                const size_t l = strlen(named[i].name);
                if ((size_t)(end - in - 1) >= l && memcmp(in + 1, named[i].name, l) == 0) {
                    letter[0] = named[i].letter;
                    used = l + 1;
                }
            }
            const char *semicolon = memchr(in, ';', end - in < 11 ? end - in : 11);
            if (used == 1 && semicolon && semicolon - in > 2 && in[1] == '#') {
                const bool hex = in[2] == 'x' || in[2] == 'X';
                const uint32_t code = (uint32_t)strtoul(in + (hex ? 3 : 2), NULL, hex ? 16 : 10);
                if (code) {
                    length = utf8(code, letter);
                    used = semicolon - in + 1;
                }
            }
        }
        if (n + length >= room) break;
        memcpy(out + n, letter, length);
        n += length;
        in += used;
    }
    /* Not half of a letter */
    if (in < end) {
        size_t start = n;
        while (start > 0 && ((unsigned char)out[start - 1] & 0xC0) == 0x80) start--;
        if (start > 0 && (unsigned char)out[start - 1] >= 0xC0) {
            const unsigned char lead = (unsigned char)out[start - 1];
            const size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
            if (n - (start - 1) < need) n = start - 1;
        }
    }
    out[n] = '\0';
}

/* The value of an attribute of the tag, into @a out. Empty when it has none. */
static void attribute(const char *tag, const char *name, char *out, size_t room)
{
    out[0] = '\0';
    const size_t length = strlen(name);
    for (const char *p = tag; (p = strstr(p, name)) != NULL; p += length) {
        if (p == tag || !isspace((unsigned char)p[-1]) || p[length] != '=') continue;
        const char quote = p[length + 1];
        if (quote != '"' && quote != '\'') return;
        const char *start = p + length + 2, *end = strchr(start, quote);
        if (end) copy(out, room, start, end - start);
        return;
    }
}

static void end_text(eos_rss_t *r)
{
    if (!r->capture[0]) return;
    const size_t n = r->text_length;
    if (r->in_item) {
        if (!strcmp(r->capture, "title")) copy(r->current.title, sizeof(r->current.title), r->text, n);
        else if (!strcmp(r->capture, "pubDate")) copy(r->current.date, sizeof(r->current.date), r->text, n);
        else if (!strcmp(r->capture, "itunes:duration")) copy(r->current.duration, sizeof(r->current.duration), r->text, n);
    } else if (!strcmp(r->capture, "url") && r->in_image) {
        if (!r->image[0]) copy(r->image, sizeof(r->image), r->text, n);
    } else if (!strcmp(r->capture, "title") && !r->in_image && !r->title[0]) {
        copy(r->title, sizeof(r->title), r->text, n);
    }
    r->capture[0] = '\0';
    r->text_length = 0;
}

static void on_tag(eos_rss_t *r)
{
    const char *tag = r->tag;
    if (tag[0] == '?' || tag[0] == '!') return;
    const bool closing = tag[0] == '/', self_closing = r->tag_length && tag[r->tag_length - 1] == '/';
    const char *start = tag + closing;
    size_t length = 0;
    while (start[length] && !isspace((unsigned char)start[length]) && start[length] != '/') length++;
    char name[20] = "";
    if (length < sizeof(name)) memcpy(name, start, length);

    if (closing) {
        if (r->capture[0] && !strcmp(name, r->capture)) end_text(r);
        if (!strcmp(name, "image")) r->in_image = false;
        if (!strcmp(name, "item") && r->in_item) {
            r->in_item = false;
            if (r->current.url[0] && r->count < EOS_RSS_EPISODES) r->episodes[r->count++] = r->current;
        }
        return;
    }
    if (!strcmp(name, "item")) {
        r->in_item = true;
        memset(&r->current, 0, sizeof(r->current));
        return;
    }
    if (!strcmp(name, "itunes:image") && !r->in_item) {
        char href[EOS_RSS_URL];
        attribute(tag, "href", href, sizeof(href));
        if (href[0]) strcpy(r->image, href);       /* rather than image/url */
        return;
    }
    if (!strcmp(name, "enclosure") && r->in_item) {
        char type[32];
        attribute(tag, "type", type, sizeof(type));
        if (!r->current.url[0] && (!type[0] || !strncmp(type, "audio", 5))) attribute(tag, "url", r->current.url, sizeof(r->current.url));
        return;
    }
    if (self_closing) return;
    if (!strcmp(name, "image") && !r->in_item) {
        r->in_image = true;
        return;
    }
    if ((!strcmp(name, "url") && r->in_image) || !strcmp(name, "title") || (r->in_item && (!strcmp(name, "pubDate") || !strcmp(name, "itunes:duration")))) {
        strcpy(r->capture, name);
        r->text_length = 0;
    }
}

static void keep(eos_rss_t *r, char c)
{
    if (r->capture[0] && r->text_length < EOS_RSS_TEXT - 1) r->text[r->text_length++] = c;
}

static void feed(eos_rss_t *r, char c)
{
    switch (r->mode) {
        case TEXT:
            if (c == '<') {
                r->mode = TAG;
                r->tag_length = 0;
                r->tag[0] = '\0';
            } else {
                keep(r, c);
            }
            break;
        case TAG:
            if (c == '>') {
                r->mode = TEXT;
                on_tag(r);
                break;
            }
            if (r->tag_length < EOS_RSS_TAG - 1) {
                r->tag[r->tag_length++] = c;
                r->tag[r->tag_length] = '\0';
            }
            if (!strcmp(r->tag, "![CDATA[")) r->mode = CDATA, r->window = 0;
            else if (!strcmp(r->tag, "!--")) r->mode = COMMENT, r->window = 0;
            break;
        case CDATA:
            r->window = r->window << 8 | (uint8_t)c;
            if ((r->window & 0xFFFFFF) == (']' << 16 | ']' << 8 | '>')) {
                r->mode = TEXT;
                if (r->text_length >= 2 && !memcmp(r->text + r->text_length - 2, "]]", 2)) r->text_length -= 2;
            } else {
                keep(r, c);
            }
            break;
        default:
            r->window = r->window << 8 | (uint8_t)c;
            if ((r->window & 0xFFFFFF) == ('-' << 16 | '-' << 8 | '>')) r->mode = TEXT;
    }
}

void eos_rss_start(eos_rss_t *rss) { memset(rss, 0, sizeof(*rss)); }

bool eos_rss_feed(eos_rss_t *rss, const char *data, size_t size)
{
    for (size_t i = 0; i < size && rss->count < EOS_RSS_EPISODES; i++) feed(rss, data[i]);
    return rss->count < EOS_RSS_EPISODES;
}
