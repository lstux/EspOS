/* Host test of the reading of podcast feeds, with the cases of DuskDawnRadio's. */
#include "eos_rss.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_failed;
static eos_rss_t s_rss;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

static void parse(const char *xml)
{
    eos_rss_start(&s_rss);
    for (const char *c = xml; *c; c++) eos_rss_feed(&s_rss, c, 1);
}

int main(void)
{
    parse("<?xml version=\"1.0\"?>\n<!-- a comment with <item> inside -->\n<rss><channel>\n"
          "<title><![CDATA[Les P'tits Bouts & Cie]]></title><image><title>Logo</title></image>\n"
          "<item><title>Épisode 2 &amp; fin</title><description><![CDATA[<title>trap</title>]]></description>\n"
          "<enclosure url=\"https://e.fr/ep2.mp3?a=1&amp;b=2\" length=\"1\" type=\"audio/mpeg\"/>\n"
          "<pubDate>Sat, 19 Dec 2026 06:00:00 +0100</pubDate><itunes:duration>00:52:10</itunes:duration></item>\n"
          "<item><title>No sound</title><enclosure url=\"https://e.fr/i.jpg\" type=\"image/jpeg\" /></item>\n"
          "<item><title>Épisode 1 &#233;t&#xE9;</title><enclosure type='audio/mpeg' url='http://e.fr/ep1.mp3'/></item>\n"
          "</channel></rss>");
    check("title of the show", !strcmp(s_rss.title, "Les P'tits Bouts & Cie"));
    check("no picture", !s_rss.image[0]);
    check("two episodes with sound", s_rss.count == 2);
    check("title", !strcmp(s_rss.episodes[0].title, "Épisode 2 & fin"));
    check("address", !strcmp(s_rss.episodes[0].url, "https://e.fr/ep2.mp3?a=1&b=2"));
    check("date", !strcmp(s_rss.episodes[0].date, "Sat, 19 Dec 2026 06:00:00 +0100"));
    check("length", !strcmp(s_rss.episodes[0].duration, "00:52:10"));
    check("numbered entities", !strcmp(s_rss.episodes[1].title, "Épisode 1 été"));
    check("single quotes", !strcmp(s_rss.episodes[1].url, "http://e.fr/ep1.mp3"));

    parse("<rss><channel><title>C</title><image><url>https://e.fr/logo.png</url><title>Not it</title></image>"
          "<item><title>A</title><itunes:image href=\"https://e.fr/ep.jpg\"/><enclosure url=\"u\"/></item></channel></rss>");
    check("title not taken from the picture", !strcmp(s_rss.title, "C"));
    check("picture of image/url", !strcmp(s_rss.image, "https://e.fr/logo.png"));
    parse("<channel><itunes:image href=\"https://e.fr/s.jpg?a=1&amp;b=2\" /><image><url>https://e.fr/logo.png</url></image></channel>");
    check("itunes:image comes first", !strcmp(s_rss.image, "https://e.fr/s.jpg?a=1&b=2"));

    eos_rss_start(&s_rss);
    int more = 1;
    for (int i = 0; i < 50 && more; i++) {
        char item[100];
        snprintf(item, sizeof(item), "<item><title>E%d</title><enclosure url=\"u%d\"/></item>", i, i);
        more = eos_rss_feed(&s_rss, item, strlen(item));
    }
    check("at most 30", s_rss.count == EOS_RSS_EPISODES && !more && !strcmp(s_rss.episodes[29].title, "E29"));

    parse("<item><title>&unknown; & &#; &</title><enclosure url=\"u\"/></item>");
    check("unknown entities stay", !strcmp(s_rss.episodes[0].title, "&unknown; & &#; &"));
    /* Too long, everywhere: cut, and no overflow */
    char *big = malloc(20000);
    strcpy(big, "<item><title>");
    for (int i = 0; i < 300; i++) strcat(big, "é");
    strcat(big, "</title><enclosure url=\"");
    strcat(big, "u");
    strcat(big, "\"/></item>");
    parse(big);
    free(big);
    check("long title cut between letters", strlen(s_rss.episodes[0].title) == EOS_RSS_TITLE - 2);

    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
