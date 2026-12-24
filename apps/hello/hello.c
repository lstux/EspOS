#include "eos_app.h"

static int hello_main(int argc, char **argv)
{
    eos_info_t info;
    eos_info(&info);
    printf("Hello from %s, on %s with EspOS %s\n", argv[0], info.board, eos_version());
    for (int i = 1; i < argc; i++) printf("  argument %d: %s\n", i, argv[i]);
    printf("Free RAM: %u bytes\n", (unsigned)info.ram_free);
    return 0;
}

EOS_APP(hello_main)
