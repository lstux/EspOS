/*
 * Bluetooth LE keyboards, mice and gamepads. Their keys come out of eos_input.h, like those of the board.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EOS_BT_MAX_SAVED 4
#define EOS_BT_NAME_SIZE 32

typedef struct { uint8_t type, value[6]; } eos_bt_address_t;

enum { EOS_BT_KEYBOARD = 1, EOS_BT_MOUSE = 2, EOS_BT_GAMEPAD = 4 };

typedef struct {
    eos_bt_address_t address;
    char name[EOS_BT_NAME_SIZE];
    uint8_t kinds;              /* EOS_BT_KEYBOARD... 0 when it isn't known yet */
    int8_t rssi;                /* from a search only */
    bool connected;
    int8_t battery;             /* percent, -1 when it isn't known */
} eos_bt_device_t;

typedef enum {
    EOS_BT_ERROR_NONE,
    EOS_BT_ERROR_UNREACHABLE,
    EOS_BT_ERROR_PAIRING,
    EOS_BT_ERROR_NOT_SUPPORTED, /* not a keyboard, a mouse or a gamepad */
} eos_bt_error_t;

typedef struct {
    bool supported;             /* this firmware has Bluetooth */
    bool enabled;               /* from the next start, see eos_bt_enable() */
    bool running;
    bool connecting;            /* to the device given to eos_bt_connect() */
    int connected;              /* how many devices */
    uint32_t passkey;           /* to type on the keyboard, 0 when there is none */
    eos_bt_error_t error;       /* of the last eos_bt_connect() */
} eos_bt_status_t;

/** Starts Bluetooth when it is enabled. The saved devices connect on their own when they are switched on. */
esp_err_t eos_bt_start(void);
void eos_bt_status(eos_bt_status_t *out);
/** Bluetooth takes a lot of memory: this is saved, and done at the next start. */
esp_err_t eos_bt_enable(bool enable);

/** Looks for devices for some seconds. @param[in,out] count the size of @a out, then the number of devices, closest first */
esp_err_t eos_bt_scan(eos_bt_device_t *out, size_t *count);
/** Pairs with a device that eos_bt_scan() found, and saves it. Returns right away, see eos_bt_status(). */
esp_err_t eos_bt_connect(const eos_bt_device_t *device);
/** @return the number of saved devices */
size_t eos_bt_saved(eos_bt_device_t out[EOS_BT_MAX_SAVED]);
esp_err_t eos_bt_forget(const eos_bt_address_t *address);

/** In the emulator only: a simulated device of that kind sends a report. */
esp_err_t eos_bt_simulate(int kind, uint8_t report, const uint8_t *data, size_t size);

/** Letters printed on the keyboards: "azerty" or "qwerty". Saved. */
esp_err_t eos_bt_set_layout(const char *layout);
const char *eos_bt_layout(void);

#ifdef __cplusplus
}
#endif
