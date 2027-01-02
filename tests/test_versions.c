/* Host test of the comparison of versions. */
#include "eos_versions.h"

#include <stdio.h>

static int s_failed;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

int main(void)
{
    check("a later minor", eos_version_newer("0.20.0+1a2b3c4", "0.19.0"));
    check("numbers, not letters", eos_version_newer("0.100.0", "0.99.9") && eos_version_newer("1.0.0", "0.100.0"));
    check("the same", !eos_version_newer("0.19.0+abc", "0.19.0"));
    check("an older one", !eos_version_newer("0.18.1", "0.19.0"));
    check("nonsense", !eos_version_newer("latest", "0.19.0") && !eos_version_newer("", "0.19.0"));
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
