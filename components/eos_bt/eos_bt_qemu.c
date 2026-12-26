/* The emulator has no radio. This stands in for eos_bt_radio.c, with three made-up devices. */
#include "eos_bt_priv.h"
#include "eos_hid_samples.h"

#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const eos_bt_device_t s_devices[] = {
    { { 1, { 1, 2, 3, 4, 5, 0xC1 } }, "Clavier de test", EOS_BT_KEYBOARD, -45, false, -1 },
    { { 1, { 1, 2, 3, 4, 5, 0xC2 } }, "Souris de test", EOS_BT_MOUSE, -58, false, -1 },
    { { 1, { 1, 2, 3, 4, 5, 0xC3 } }, "Manette de test", EOS_BT_GAMEPAD, -70, false, -1 },
};

esp_err_t eos_bt_radio_start(void) { return ESP_OK; }
void eos_bt_radio_release(void) { }

esp_err_t eos_bt_scan(eos_bt_device_t *out, size_t *count)
{
    if (!eos_bt_state.running) return ESP_ERR_INVALID_STATE;
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (*count > 3) *count = 3;
    memcpy(out, s_devices, *count * sizeof(*out));
    return ESP_OK;
}

static void connect_task(void *arg)
{
    const eos_bt_device_t *device = arg;
    if (device->kinds == EOS_BT_KEYBOARD) {
        eos_bt_state.passkey = 123456;
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    eos_hid_t *hid = calloc(1, sizeof(*hid));
    eos_bt_lock();
    eos_bt_slot_t *slot = hid ? eos_bt_slot_for(&device->address) : NULL;
    if (slot) {
        if (device->kinds == EOS_BT_KEYBOARD) eos_hid_parse(hid, 0, s_keyboard, sizeof(s_keyboard));
        if (device->kinds == EOS_BT_MOUSE) eos_hid_parse(hid, 0, s_mouse, sizeof(s_mouse));
        if (device->kinds == EOS_BT_GAMEPAD) eos_hid_parse(hid, 0, s_gamepad, sizeof(s_gamepad));
        eos_bt_disconnected(slot);
        slot->info = *device;
        slot->info.connected = true;
        slot->info.battery = 80;
        slot->hid = hid;
        eos_bt_store(slot);
    }
    eos_bt_state.passkey = 0;
    eos_bt_state.connecting = false;
    eos_bt_unlock();
    vTaskDelete(NULL);
}

esp_err_t eos_bt_connect(const eos_bt_device_t *device)
{
    for (int i = 0; i < 3; i++) {
        if (memcmp(&s_devices[i].address, &device->address, sizeof(device->address)) != 0) continue;
        eos_bt_state.connecting = true;
        return xTaskCreate(connect_task, "bt_connect", 4096, (void *)&s_devices[i], 3, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t eos_bt_forget(const eos_bt_address_t *address)
{
    eos_bt_lock();
    eos_bt_slot_t *slot = eos_bt_find(address);
    if (slot) {
        eos_bt_disconnected(slot);
        slot->used = false;
        eos_bt_store(slot);
    }
    eos_bt_unlock();
    return ESP_OK;
}

esp_err_t eos_bt_simulate(int kind, uint8_t report, const uint8_t *data, size_t size)
{
    esp_err_t err = ESP_ERR_NOT_FOUND;
    eos_bt_lock();
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) {
        if (!eos_bt_slots[i].used || !eos_bt_slots[i].hid || !(eos_bt_slots[i].info.kinds & kind)) continue;
        eos_hid_report(eos_bt_slots[i].hid, report, data, size);
        err = ESP_OK;
    }
    eos_bt_unlock();
    return err;
}
