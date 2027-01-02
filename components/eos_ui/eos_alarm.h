/* When the alarm clock rings, and its settings as they are kept. No interface, for the tests. */
#pragma once
#include <stdbool.h>
#include <time.h>

#define EOS_ALARM_SOURCE 256

typedef struct {
    bool on;
    int hour, minute;
    unsigned days;                  /* bit 0: Monday. 0: once, then off */
    int volume;                     /* 0 to 100, reached little by little */
    char source[EOS_ALARM_SOURCE];  /* a file or an address; empty: the beeps of the system */
} eos_alarm_t;

/** "on 7 30 31 60 source". @return false, with the alarm off at 7:00 on the working days, for what is not that */
bool eos_alarm_parse(const char *text, eos_alarm_t *alarm);
void eos_alarm_format(const eos_alarm_t *alarm, char *out, size_t size);
/** True during the minute when it has to ring. @param now local time */
bool eos_alarm_due(const eos_alarm_t *alarm, const struct tm *now);
/** Minutes from @a now to the next ring, or -1 when it is off */
int eos_alarm_wait(const eos_alarm_t *alarm, const struct tm *now);
