/*
 * Checks how EspOS reads the reports of Bluetooth keyboards, mice and gamepads. Runs on a computer:
 *     cc -Wall -Wextra -fsanitize=address,undefined -I components/eos_bt -I tests/host -I components/eos_input/include \
 *         tests/test_hid.c components/eos_bt/eos_hid.c -o /tmp/test_hid && /tmp/test_hid
 */
#include "eos_hid.h"
#include "eos_hid_samples.h"
#include "eos_input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static eos_key_t s_keys[64], s_held;
static int s_key_count, s_x, s_y, s_wheel, s_failed;
static uint8_t s_buttons, s_pad;

void eos_key_send(eos_key_t key) { if (s_key_count < 64) s_keys[s_key_count++] = key; }
void eos_key_hold(eos_key_t key) { s_held = key; }
void eos_pad_report(uint8_t state) { s_pad = state; }
void eos_mouse_report(int dx, int dy, int wheel, uint8_t buttons) { s_x += dx; s_y += dy; s_wheel += wheel; s_buttons = buttons; }

static void check(const char *name, int good)
{
    printf("%s  %s\n", good ? "ok  " : "FAIL", name);
    s_failed += !good;
}

static int sent(const eos_key_t *keys, int count)
{
    const int same = s_key_count == count && memcmp(s_keys, keys, count * sizeof(*keys)) == 0;
    if (!same) {
        printf("      got:");
        for (int i = 0; i < s_key_count; i++) printf(" 0x%x", s_keys[i]);
        printf("\n");
    }
    s_key_count = 0;
    return same;
}
#define SENT(...) sent((const eos_key_t[]){ __VA_ARGS__ }, sizeof((const eos_key_t[]){ __VA_ARGS__ }) / sizeof(eos_key_t))
#define REPORT(hid, id, ...) eos_hid_report(hid, id, (const uint8_t[]){ __VA_ARGS__ }, sizeof((const uint8_t[]){ __VA_ARGS__ }))

static void test_keyboard(void)
{
    eos_hid_t hid = { 0 };
    check("keyboard: descriptor", eos_hid_parse(&hid, 0, s_keyboard, sizeof(s_keyboard)) && hid.kinds == EOS_HID_KEYBOARD);
    REPORT(&hid, 1, 0, 0, 0x04);
    check("AZERTY: the key where QWERTY has A", SENT('q'));
    check("held", s_held == 'q');
    REPORT(&hid, 1, 0, 0, 0x04, 0x05);
    check("second key while the first is down", SENT('b'));
    REPORT(&hid, 1, 0, 0, 0, 0, 0, 0, 0, 0);
    check("released", s_key_count == 0);
    REPORT(&hid, 1, 0x02, 0, 0x04);
    check("Shift that comes with the letter", SENT('Q'));
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 1, 0, 0, 0x1F);
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 1, 0x40, 0, 0x27);
    REPORT(&hid, 1, 0, 0, 0x33);
    check("accents, AltGr and M", SENT(0xE9, '@', 'm'));
    REPORT(&hid, 1, 0, 0, 0x2F);
    REPORT(&hid, 1, 0, 0, 0x08);
    REPORT(&hid, 1, 0x20, 0, 0x2F);
    REPORT(&hid, 1, 0, 0, 0x0C);
    REPORT(&hid, 1, 0, 0, 0x2F);
    REPORT(&hid, 1, 0, 0, 0x05);
    check("circumflex and diaeresis", SENT(0xEA, 0xEF, '^', 'b'));
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 1, 0, 0, 0x39);
    REPORT(&hid, 1, 0, 0, 0x08, 0x1F);
    REPORT(&hid, 1, 0, 0, 0x39);
    check("Caps Lock changes letters only", SENT('E', 0xE9));
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 1, 0x01, 0, 0x06);
    check("Ctrl + C types nothing", s_key_count == 0);
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 1, 0, 0, 1, 1, 1, 1, 1, 1);
    REPORT(&hid, 1, 0, 0, 0x28, 0x52, 0x29, 0x2A);
    check("special keys", SENT(EOS_KEY_ENTER, EOS_KEY_UP, EOS_KEY_ESC, EOS_KEY_BACKSPACE));
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 1, 0x08, 0, 0);
    REPORT(&hid, 1, 0, 0, 0);
    REPORT(&hid, 2, 0x24, 0x02);
    REPORT(&hid, 2, 0, 0);
    check("Windows key alone, then the back key", SENT(EOS_KEY_START, EOS_KEY_BACK));
    eos_hid_set_azerty(false);
    REPORT(&hid, 1, 0, 0, 0x04);
    REPORT(&hid, 1, 0x02, 0, 0x1F);
    check("QWERTY", SENT('a', '@'));
    eos_hid_set_azerty(true);
    eos_hid_release(&hid);
    check("nothing held after the end", s_held == EOS_KEY_NONE && hid.pressed_count == 0);
}

static void test_mouse(void)
{
    eos_hid_t hid = { 0 };
    check("mouse: descriptor", eos_hid_parse(&hid, 0, s_mouse, sizeof(s_mouse)) && hid.kinds == EOS_HID_MOUSE);
    REPORT(&hid, 3, 0x01, 0x05, 0xD0, 0xFF, 0xFF);       /* x = 5, y = -3 on 12 bits */
    check("moves and buttons", s_x == 5 && s_y == -3 && s_wheel == -1 && s_buttons == EOS_MOUSE_LEFT);
    REPORT(&hid, 3, 0x02, 0, 0, 0, 0);
    check("right button", s_buttons == EOS_MOUSE_RIGHT && s_x == 5);
    REPORT(&hid, 4, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF);
    check("unknown report", s_x == 5);
}

static void test_gamepad(void)
{
    eos_hid_t hid = { 0 };
    check("gamepad: descriptor", eos_hid_parse(&hid, 1, s_gamepad, sizeof(s_gamepad)) && hid.kinds == EOS_HID_GAMEPAD);
    const uint16_t id = 1 << 8 | 1;
    REPORT(&hid, id, 0x00, 0x80, 0x00, 0x80, 0, 0, 0);
    check("at rest", s_pad == 0);
    REPORT(&hid, id, 0x00, 0x80, 0x00, 0x80, 2, 0x01, 0x08);
    check("hat, A and Start", s_pad == (EOS_PAD_UP | EOS_PAD_RIGHT | EOS_PAD_A | EOS_PAD_START));
    REPORT(&hid, id, 0x00, 0x00, 0xFF, 0xFF, 0, 0x02, 0);
    check("stick and B", s_pad == (EOS_PAD_LEFT | EOS_PAD_DOWN | EOS_PAD_B));
    eos_hid_release(&hid);
    check("released", s_pad == 0);
    check("no key was typed", s_key_count == 0);
}

/* A device can send anything */
static void test_garbage(void)
{
    srand(1);
    for (int i = 0; i < 200000; i++) {
        eos_hid_t hid = { 0 };
        uint8_t bytes[128];
        const uint8_t *sources[] = { s_keyboard, s_mouse, s_gamepad };
        const size_t sizes[] = { sizeof(s_keyboard), sizeof(s_mouse), sizeof(s_gamepad) };
        const int which = i % 4;
        const size_t size = which == 3 ? (size_t)rand() % sizeof(bytes) : sizes[which];
        for (size_t j = 0; j < size; j++) bytes[j] = which == 3 ? rand() : sources[which][j];
        for (int j = 0; j < 4 && size; j++) bytes[rand() % size] = rand();
        uint8_t *exact = malloc(size + 1);              /* so that reading past the end is seen */
        memcpy(exact, bytes, size);
        eos_hid_parse(&hid, 0, exact, size);
        for (int id = 0; id < 4; id++) eos_hid_report(&hid, id, exact, size);
        eos_hid_release(&hid);
        free(exact);
        s_key_count = 0;
    }
    check("200000 broken descriptors and reports", 1);
}

int main(void)
{
    test_keyboard();
    test_mouse();
    test_gamepad();
    test_garbage();
    printf("\n%s\n", s_failed ? "Some checks failed" : "All passed");
    return s_failed != 0;
}
