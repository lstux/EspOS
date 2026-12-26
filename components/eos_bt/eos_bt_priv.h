#pragma once
#include "eos_bt.h"
#include "eos_hid.h"

/* The radio, or its simulation in the emulator */
esp_err_t eos_bt_radio_start(void);
/** Gives back the memory that the chip keeps for Bluetooth */
void eos_bt_radio_release(void);

/* ---- Saved devices. Hold the lock to use them. ---- */

typedef struct {
    bool used;
    eos_bt_device_t info;
    eos_hid_t *hid;             /* while it is connected */
    uint16_t connection;
} eos_bt_slot_t;

extern eos_bt_slot_t eos_bt_slots[EOS_BT_MAX_SAVED];
extern eos_bt_status_t eos_bt_state;

void eos_bt_lock(void);
void eos_bt_unlock(void);
eos_bt_slot_t *eos_bt_find(const eos_bt_address_t *address);
/** The place of a device, a new one if needed. NULL when there is none left. */
eos_bt_slot_t *eos_bt_slot_for(const eos_bt_address_t *address);
/** Writes the slot to the settings, or removes it from there when it isn't used. */
void eos_bt_store(const eos_bt_slot_t *slot);
/** The device went away: releases its keys and its memory. */
void eos_bt_disconnected(eos_bt_slot_t *slot);
