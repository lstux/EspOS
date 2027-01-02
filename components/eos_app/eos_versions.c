#include "eos_versions.h"

#include <stdio.h>

bool eos_version_newer(const char *candidate, const char *current)
{
    int a[3] = { 0 }, b[3] = { 0 };
    if (sscanf(candidate, "%d.%d.%d", &a[0], &a[1], &a[2]) != 3) return false;
    sscanf(current, "%d.%d.%d", &b[0], &b[1], &b[2]);
    for (int i = 0; i < 3; i++) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}
