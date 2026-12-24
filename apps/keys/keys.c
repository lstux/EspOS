/* Shows the keys, the buttons and the state of the gamepad. An example of how an app reads them. */
#include "eos_app.h"
#include "eos_input.h"

static int keys_main(int argc, char **argv)
{
    printf("Press keys. Back (or Esc) to quit, or nothing for 20 seconds.\n");
    eos_key_grab(true);
    eos_key_t key;
    while (eos_key_read(&key, 20000) && key != EOS_KEY_BACK && key != EOS_KEY_ESC) {
        const char *name = eos_key_name(key);
        if (name) printf("%s", name);
        else printf("0x%02x", key);
        if (eos_gamepad_state()) printf("  gamepad 0x%02x", eos_gamepad_state());
        printf("\n");
    }
    eos_key_grab(false);
    return 0;
}

EOS_APP(keys_main)
