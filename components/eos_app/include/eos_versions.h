/* Which of two versions is the later one. No hardware, for the tests. */
#pragma once

#include <stdbool.h>

/** "0.20.0+1a2b3c4" is newer than "0.19.0": the three numbers count, not what follows */
bool eos_version_newer(const char *candidate, const char *current);
