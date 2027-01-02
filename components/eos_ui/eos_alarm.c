#include "eos_alarm.h"

#include <stdio.h>
#include <string.h>

#define DAY (24 * 60)

bool eos_alarm_parse(const char *text, eos_alarm_t *alarm)
{
    int on, hour, minute, volume, used = 0;
    unsigned days;
    *alarm = (eos_alarm_t){ .hour = 7, .days = 0x1F, .volume = 50 };
    if (!text || sscanf(text, "%d %d %d %u %d%n", &on, &hour, &minute, &days, &volume, &used) != 5) return false;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || days > 0x7F || volume < 0 || volume > 100) return false;
    alarm->on = on != 0;
    alarm->hour = hour;
    alarm->minute = minute;
    alarm->days = days;
    alarm->volume = volume;
    const char *source = text + used;
    while (*source == ' ') source++;
    snprintf(alarm->source, sizeof(alarm->source), "%s", source);
    return true;
}

void eos_alarm_format(const eos_alarm_t *alarm, char *out, size_t size)
{
    snprintf(out, size, "%d %d %d %u %d %s", alarm->on, alarm->hour, alarm->minute, alarm->days, alarm->volume, alarm->source);
}

/* Of a struct tm, which counts from Sunday */
static int from_monday(const struct tm *now) { return (now->tm_wday + 6) % 7; }

static bool rings_on(const eos_alarm_t *alarm, int day) { return !alarm->days || alarm->days & 1u << day; }

bool eos_alarm_due(const eos_alarm_t *alarm, const struct tm *now)
{
    return alarm->on && now->tm_hour == alarm->hour && now->tm_min == alarm->minute && rings_on(alarm, from_monday(now));
}

int eos_alarm_wait(const eos_alarm_t *alarm, const struct tm *now)
{
    if (!alarm->on) return -1;
    const int at = alarm->hour * 60 + alarm->minute, time = now->tm_hour * 60 + now->tm_min;
    for (int ahead = 0; ahead <= 7; ahead++) {
        const int wait = ahead * DAY + at - time;
        if (wait > 0 && rings_on(alarm, (from_monday(now) + ahead) % 7)) return wait;
    }
    return -1;
}
