/* Host test of the list of web radios. */
#include "eos_stations.h"

#include <stdio.h>
#include <string.h>

static int s_failed;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

int main(void)
{
    eos_station_t s;
    check("name and address", eos_station_parse("FIP | http://a.b/fip.mp3\n", &s) && !strcmp(s.name, "FIP") && !strcmp(s.url, "http://a.b/fip.mp3"));
    check("Windows line end", eos_station_parse("X|https://a.b/x\r\n", &s) && !strcmp(s.url, "https://a.b/x"));
    check("byte order mark", eos_station_parse("\xEF\xBB\xBFX|http://a", &s) && !strcmp(s.name, "X"));
    check("address alone", eos_station_parse("  http://a.b/c  ", &s) && !strcmp(s.name, "http://a.b/c"));
    check("comment", !eos_station_parse("# http://a.b", &s));
    check("empty", !eos_station_parse("   \n", &s));
    check("no address", !eos_station_parse("FIP | fip.mp3", &s));
    check("picture", eos_station_parse("FIP | http://a.b/f | https://a.b/i.png\n", &s) && !strcmp(s.url, "http://a.b/f") && !strcmp(s.image, "https://a.b/i.png"));
    check("picture file", eos_station_parse("FIP|http://a|/sd/i.jpg", &s) && !strcmp(s.image, "/sd/i.jpg"));
    check("no picture", eos_station_parse("FIP | http://a", &s) && !s.image[0]);
    check("not a picture", eos_station_parse("FIP | http://a | none", &s) && !s.image[0] && !strcmp(s.url, "http://a"));
    char line[400] = "http://";
    memset(line + 7, 'a', 300);
    check("too long", !eos_station_parse(line, &s));
    char accents[200] = "";
    for (int i = 0; i < 40; i++) strcat(accents, "é");
    strcat(accents, "|http://a");
    check("long name cut between letters", eos_station_parse(accents, &s) && strlen(s.name) == 46);
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
