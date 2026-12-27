/* No dependency, to be tested on a computer: tests/test_battery.c. */
#include "eos_battery_curve.h"

/*
 * Every 10 %, from https://www.circuits-diy.com/tools/lipo-voltage-to-charge-percentage-estimator. The voltage hardly
 * moves between 20 and 60 %, then falls at the end.
 */
static const short s_mv[] = { 3270, 3690, 3730, 3770, 3800, 3840, 3870, 3950, 4020, 4110, 4200 };

int eos_battery_percent(int mv)
{
    if (mv <= s_mv[0]) return 0;
    for (int i = 1; i <= 10; i++) {
        if (mv < s_mv[i]) return (i - 1) * 10 + (mv - s_mv[i - 1]) * 10 / (s_mv[i] - s_mv[i - 1]);
    }
    return 100;
}
