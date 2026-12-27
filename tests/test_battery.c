/*
 * Checks the battery level estimated from the voltage. Runs on a computer:
 *     cc -Wall -Wextra -fsanitize=address,undefined -I components/eos_core \
 *         tests/test_battery.c components/eos_core/eos_battery_curve.c -o /tmp/test_battery && /tmp/test_battery
 */
#include "eos_battery_curve.h"

#include <stdio.h>

static int s_failed;

static void check(const char *name, int good)
{
    printf("%s  %s\n", good ? "ok  " : "FAIL", name);
    s_failed += !good;
}

int main(void)
{
    check("empty and below", eos_battery_percent(3270) == 0 && eos_battery_percent(2500) == 0);
    check("full and above", eos_battery_percent(4200) == 100 && eos_battery_percent(5000) == 100);
    check("points of the curve", eos_battery_percent(3690) == 10 && eos_battery_percent(3840) == 50 && eos_battery_percent(4110) == 90);
    check("between two points", eos_battery_percent(3480) == 5 && eos_battery_percent(3820) == 45);
    int rises = 1;
    for (int mv = 3000; mv < 4400; mv++) rises &= eos_battery_percent(mv + 1) >= eos_battery_percent(mv);
    check("never goes down as the voltage rises", rises);
    return s_failed != 0;
}
