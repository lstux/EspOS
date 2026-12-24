/*
 * What a keyboard, mouse or gamepad sends: the report descriptor says where each key, button and axis is in the reports.
 * No dependency on the radio, so that it is tested on a computer (tests/test_hid.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EOS_HID_FIELDS 48
#define EOS_HID_PRESSED 16

enum { EOS_HID_KEYBOARD = 1, EOS_HID_MOUSE = 2, EOS_HID_GAMEPAD = 4 };

typedef struct {
    uint16_t report;            /* number of the descriptor << 8 | report ID */
    uint16_t bit;
    uint16_t page, usage;       /* of the first value */
    uint16_t count;             /* values that follow each other, each with the next usage */
    uint8_t size;               /* bits of a value */
    bool array;                 /* each value is the usage of a key that is down */
    bool relative;
    uint8_t kind;               /* the device it belongs to, EOS_HID_KEYBOARD... 0 for another */
    int32_t min, max;
} eos_hid_field_t;

typedef struct {
    eos_hid_field_t fields[EOS_HID_FIELDS];
    size_t field_count;
    uint8_t kinds;              /* what the device is: a keyboard can have a mouse too */
    struct { uint16_t report, page, usage; } pressed[EOS_HID_PRESSED];
    size_t pressed_count;
    uint8_t hat, stick;         /* EOS_PAD_... directions */
    bool caps_lock;
    bool alone;                 /* the Windows key went down and no other since */
    uint16_t accent;            /* dead key that waits for its letter */
} eos_hid_t;

/** Adds what a report descriptor describes. @return false when it isn't valid, or has nothing of use */
bool eos_hid_parse(eos_hid_t *hid, uint8_t number, const uint8_t *descriptor, size_t size);
/** Handles a report without its ID: sends keys, moves the mouse... */
void eos_hid_report(eos_hid_t *hid, uint16_t report, const uint8_t *data, size_t size);
/** The device is gone: nothing is down any more. */
void eos_hid_release(eos_hid_t *hid);

/** Letters printed on Bluetooth keyboards. AZERTY at first. */
void eos_hid_set_azerty(bool azerty);
bool eos_hid_azerty(void);
