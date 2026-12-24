/*
 * The entry point of an app. The same source builds as an ELF module or as a standalone image:
 *
 *     #include "eos_app.h"
 *     static int hello_main(int argc, char **argv) { ... return 0; }
 *     EOS_APP(hello_main)
 */
#pragma once

#include <stdio.h>
#include "eos.h"

typedef int (*eos_app_main_t)(int argc, char **argv);

/** Returned by an ELF app that was built for an incompatible version of the API. */
#define EOS_APP_BAD_ABI (-1000)

#ifdef EOS_APP_ELF

#define EOS_APP(fn)                                                       \
    __attribute__((visibility("default"))) int app_main(int argc, char **argv) \
    {                                                                     \
        if (!eos_abi_supported(EOS_ABI_VERSION)) return EOS_APP_BAD_ABI;  \
        return fn(argc, argv);                                            \
    }

#else

/** Prepares the return to the OS, starts the services, runs the app and restarts. */
void eos_standalone_run(const char *name, eos_app_main_t fn);

#define EOS_APP(fn) \
    void app_main(void) { eos_standalone_run(EOS_APP_NAME, fn); }

#endif
