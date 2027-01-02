/* Host test of the places of the home screen's icons. */
#include "eos_slots.h"

#include <stdio.h>
#include <string.h>

static int s_failed;

static void check(const char *what, int ok)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    s_failed += !ok;
}

int main(void)
{
    const char *const ids[] = { "files", "calc", "/sd/bin/my app.elf", "mines" };
    int s[4];
    eos_slots_place(ids, 4, "", s);
    check("in the order of the list", s[0] == 0 && s[1] == 1 && s[2] == 2 && s[3] == 3);
    eos_slots_place(ids, 4, "5 calc\n- mines\n0 /sd/bin/my app.elf\n", s);
    check("kept places, a hole, a hidden one", s[1] == 5 && s[3] == EOS_SLOT_HIDDEN && s[2] == 0 && s[0] == 1);
    eos_slots_place(ids, 4, "3 files\n3 calc\n", s);
    check("two at one place", s[0] == 3 && s[1] == 0);
    eos_slots_place(ids, 4, "garbage\n99999 files\n2 cal\n", s);
    check("nonsense is ignored", s[0] == 0 && s[1] == 1);
    char text[200];
    const int places[] = { 4, EOS_SLOT_HIDDEN, 0, 1 };
    eos_slots_write(text, sizeof(text), ids, places, 4);
    check("written", !strcmp(text, "4 files\n- calc\n0 /sd/bin/my app.elf\n1 mines\n"));
    eos_slots_place(ids, 4, text, s);
    check("and read back", s[0] == 4 && s[1] == EOS_SLOT_HIDDEN && s[2] == 0 && s[3] == 1);
    eos_slots_write(text, 12, ids, places, 4);
    check("no half line", !strcmp(text, "4 files\n"));
    printf(s_failed ? "%d FAILED\n" : "all passed\n", s_failed);
    return s_failed != 0;
}
