/*
 * Keys, whatever they come from: the front buttons, or an M5Stack face (keyboard, gamepad, calculator).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** A character (Latin-1), or one of the codes below. */
typedef uint16_t eos_key_t;

enum {
    EOS_KEY_NONE = 0,
    EOS_KEY_BACKSPACE = 0x08,
    EOS_KEY_TAB = 0x09,
    EOS_KEY_ENTER = 0x0D,
    EOS_KEY_ESC = 0x1B,
    EOS_KEY_DELETE = 0x7F,
    EOS_KEY_UP = 0x100,
    EOS_KEY_DOWN,
    EOS_KEY_LEFT,
    EOS_KEY_RIGHT,
    EOS_KEY_HOME,
    EOS_KEY_END,
    EOS_KEY_PAGE_UP,
    EOS_KEY_PAGE_DOWN,
    EOS_KEY_INSERT,
    EOS_KEY_PREV,               /* left front button */
    EOS_KEY_OK,                 /* middle front button, gamepad A */
    EOS_KEY_NEXT,               /* right front button */
    EOS_KEY_BACK,               /* middle front button held down (left one in the interface), gamepad B */
    EOS_KEY_SELECT,             /* in the interface: recent apps. Right front button held down. */
    EOS_KEY_START,              /* in the interface: home. Middle front button held down. */
    EOS_KEY_LAST = EOS_KEY_START,
};

static inline bool eos_key_is_char(eos_key_t key)
{
    return (key >= 0x20 && key < 0x7F) || (key >= 0xA0 && key <= 0xFF);
}

/** Bits of eos_gamepad_state() */
enum {
    EOS_PAD_UP = 1 << 0, EOS_PAD_DOWN = 1 << 1, EOS_PAD_LEFT = 1 << 2, EOS_PAD_RIGHT = 1 << 3,
    EOS_PAD_A = 1 << 4, EOS_PAD_B = 1 << 5, EOS_PAD_SELECT = 1 << 6, EOS_PAD_START = 1 << 7,
};

/**
 * Waits for a key. On a touch screen, a tap is OK, a swipe is an arrow and a long touch is BACK. An app calls eos_key_grab(true) first, or the graphical interface gets the keys.
 * @return false when none came in time
 */
bool eos_key_read(eos_key_t *key, uint32_t timeout_ms);
/** While true, the graphical interface leaves the keys to the app. Reset when the app ends. */
void eos_key_grab(bool grab);
bool eos_key_grabbed(void);
/** The gamepad's buttons that are down right now. 0 without a gamepad. */
uint8_t eos_gamepad_state(void);

/** Where the finger is, in pixels. @return false when nothing touches the screen, or it isn't a touch screen */
bool eos_touch_read(int *x, int *y);
/** A second finger at the same time, for games. @return false without one, or where the panel reads only one */
bool eos_touch_read_second(int *x, int *y);

/* ---- For the system ---- */

typedef enum { EOS_FACE_AUTO, EOS_FACE_NONE = EOS_FACE_AUTO, EOS_FACE_KEYBOARD, EOS_FACE_CALCULATOR, EOS_FACE_GAMEPAD } eos_face_t;

/** Starts reading the board's buttons and face. Does nothing on a board that has neither. */
esp_err_t eos_input_start(void);
/**
 * What holding a front button down does while no app has the keys. True: back, home, recent apps, as on
 * Android. False, as in apps: the left and right ones repeat, the middle one is EOS_KEY_BACK.
 */
void eos_buttons_navigate(bool navigate);
/** The interface keeps the touch screen while an app has the keys: for an app that builds its screen with LVGL */
void eos_touch_keep_pointer(bool keep);
/** Like eos_touch_read(), without the touches that an app gets or that started in one. */
bool eos_touch_pointer(int *x, int *y);
/** True on a resistive touch screen, whose readings have to be matched to the pixels */
bool eos_touch_can_calibrate(void);
/** True until eos_touch_calibrate() has been called once. It is saved. */
bool eos_touch_needs_calibration(void);
/** What the panel measures, before the calibration. @return false when nothing touches the screen */
bool eos_touch_raw(int *x, int *y);
/**
 * Sets and saves the calibration.
 * @param raw readings at the top left, top right, bottom left and bottom right, each @a margin pixels from both edges
 * @return ESP_ERR_INVALID_RESPONSE when they don't make a rectangle
 */
esp_err_t eos_touch_calibrate(const int raw[4][2], int margin);
/** Acts as if a finger went from one place to the other in that time. Blocks. */
void eos_touch_simulate(int x1, int y1, int x2, int y2, int duration_ms);

/** Repeats a key until the next call. EOS_KEY_NONE: nothing is held down. */
void eos_key_hold(eos_key_t key);
/** What a Bluetooth gamepad has down, as EOS_PAD_... */
void eos_pad_report(uint8_t state);

enum { EOS_MOUSE_LEFT = 1, EOS_MOUSE_RIGHT = 2, EOS_MOUSE_MIDDLE = 4 };
/** Moves the pointer. The right button is BACK and the middle one START. In an app, the left one is OK. */
void eos_mouse_report(int dx, int dy, int wheel, uint8_t buttons);
/** @param[out] down the left button. @return false when the mouse has not moved for a while */
bool eos_mouse_read(int *x, int *y, bool *down);
/** Steps of the wheel since the last call, > 0 towards the top */
int eos_mouse_wheel(void);

/** Adds a key to the queue, as if it had been pressed. */
void eos_key_send(eos_key_t key);
/** Handles a byte as if the keyboard face had sent it. */
void eos_face_feed(uint8_t code);

/** The connected face. A calculator is seen as a keyboard, unless it was selected with eos_face_select(). */
eos_face_t eos_face_type(void);
/** Forces the type of the face, EOS_FACE_AUTO to detect it. Saved. */
esp_err_t eos_face_select(eos_face_t type);
eos_face_t eos_face_selected(void);

/** Called for each byte from the keyboard or calculator face, with the key it gives. NULL to stop. */
typedef void (*eos_face_monitor_t)(uint8_t code, eos_key_t key);
void eos_face_monitor(eos_face_monitor_t callback);

/** The names of special keys: "up", "ok"... NULL for a character. */
const char *eos_key_name(eos_key_t key);
/** Reads a name, a single UTF-8 character or "0x..". EOS_KEY_NONE when it is none of these. */
eos_key_t eos_key_parse(const char *text);

/** Letters as printed on the keyboard: "qwerty" (the face's own codes) or "azerty". Saved. */
esp_err_t eos_keymap_set_layout(const char *layout);
const char *eos_keymap_layout(void);
/** Gives @a code from the face another meaning. EOS_KEY_NONE removes the change. Saved. */
esp_err_t eos_keymap_set(uint8_t code, eos_key_t key);
esp_err_t eos_keymap_reset(void);
/** @return the change number @a index, false when there are no more */
bool eos_keymap_get(size_t index, uint8_t *code, eos_key_t *key);

#ifdef __cplusplus
}
#endif
