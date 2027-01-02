/* Host test of the alarm clock's times. */
#include "eos_alarm.h"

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
    eos_alarm_t a;
    check("nothing kept", !eos_alarm_parse("", &a) && !a.on && a.hour == 7 && a.days == 0x1F);
    check("read", eos_alarm_parse("1 6 45 31 60 http://a.b/c d", &a) && a.on && a.hour == 6 && a.minute == 45 && a.volume == 60 && !strcmp(a.source, "http://a.b/c d"));
    char text[300];
    eos_alarm_format(&a, text, sizeof(text));
    check("written", !strcmp(text, "1 6 45 31 60 http://a.b/c d"));
    check("without source", eos_alarm_parse("0 8 0 0 30 ", &a) && !a.source[0] && !a.on);
    check("bad hour", !eos_alarm_parse("1 24 0 0 30", &a));
    eos_alarm_parse("1 7 30 31 50", &a);                       /* Monday to Friday */
    struct tm friday = { .tm_wday = 5, .tm_hour = 7, .tm_min = 30 };
    struct tm saturday = { .tm_wday = 6, .tm_hour = 7, .tm_min = 30 };
    check("rings on Friday", eos_alarm_due(&a, &friday));
    check("not on Saturday", !eos_alarm_due(&a, &saturday));
    check("Friday 7:30 to Monday", eos_alarm_wait(&a, &friday) == 3 * 24 * 60);
    friday.tm_min = 0;
    check("half an hour before", eos_alarm_wait(&a, &friday) == 30 && !eos_alarm_due(&a, &friday));
    a.days = 0;
    check("once: any day", eos_alarm_due(&a, &saturday) && eos_alarm_wait(&a, &saturday) == 24 * 60);
    a.on = false;
    check("off", !eos_alarm_due(&a, &saturday) && eos_alarm_wait(&a, &saturday) == -1);
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
