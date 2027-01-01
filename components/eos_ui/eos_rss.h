/*
 * What a podcast needs from an RSS feed, read byte by byte as it arrives, without keeping the file: the title of
 * the show, and for each episode its title, audio address, date and length. No interface, for the tests.
 * From the parser of DuskDawnRadio (https://github.com/lstux/DuskDawnRadio, GPL-3.0).
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EOS_RSS_EPISODES 30
#define EOS_RSS_TITLE 128
#define EOS_RSS_URL 512
#define EOS_RSS_TAG 1024
#define EOS_RSS_TEXT 400

typedef struct {
    char title[EOS_RSS_TITLE];
    char url[EOS_RSS_URL];
    char date[40];          /* pubDate, as written */
    char duration[16];      /* itunes:duration, as written */
} eos_episode_t;

typedef struct {
    char title[EOS_RSS_TITLE];      /* of the show */
    char image[EOS_RSS_URL];        /* its picture: itunes:image, or else image/url */
    int count;
    eos_episode_t episodes[EOS_RSS_EPISODES];
    /* The state of the reading */
    int mode, tag_length, text_length;
    bool in_item, in_image;
    uint32_t window;
    char tag[EOS_RSS_TAG], text[EOS_RSS_TEXT], capture[20];
    eos_episode_t current;
} eos_rss_t;

/** About 20 KB: rather in PSRAM than on a stack */
void eos_rss_start(eos_rss_t *rss);
/** @return false once it has all the episodes it can hold: the rest of the feed needn't be read */
bool eos_rss_feed(eos_rss_t *rss, const char *data, size_t size);
