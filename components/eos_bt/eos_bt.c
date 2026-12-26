/* What does not depend on the radio: the settings and the list of the devices */
#include "eos_bt_priv.h"
#include "eos.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

#if CONFIG_BT_NIMBLE_ENABLED || CONFIG_EOS_BOARD_QEMU

/* An ESP32 without PSRAM has little memory left with WiFi, the display and Bluetooth: off until it is asked for */
#if CONFIG_IDF_TARGET_ESP32 && CONFIG_BT_NIMBLE_ENABLED
#define ENABLED_AT_FIRST false
#else
#define ENABLED_AT_FIRST true
#endif

eos_bt_slot_t eos_bt_slots[EOS_BT_MAX_SAVED];
eos_bt_status_t eos_bt_state = { .supported = true };
static SemaphoreHandle_t s_lock;

void eos_bt_lock(void) { if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY); }
void eos_bt_unlock(void) { if (s_lock) xSemaphoreGive(s_lock); }

eos_bt_slot_t *eos_bt_find(const eos_bt_address_t *address)
{
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) {
        if (eos_bt_slots[i].used && memcmp(&eos_bt_slots[i].info.address, address, sizeof(*address)) == 0) return &eos_bt_slots[i];
    }
    return NULL;
}

eos_bt_slot_t *eos_bt_slot_for(const eos_bt_address_t *address)
{
    eos_bt_slot_t *slot = eos_bt_find(address);
    for (int i = 0; !slot && i < EOS_BT_MAX_SAVED; i++) {
        if (eos_bt_slots[i].used) continue;
        slot = &eos_bt_slots[i];
        *slot = (eos_bt_slot_t){ .used = true, .info = { .address = *address, .battery = -1 } };
    }
    return slot;
}

/* "bt0" to "bt3": type of the address, address, kinds, name */
void eos_bt_store(const eos_bt_slot_t *slot)
{
    char key[16], text[64];
    snprintf(key, sizeof(key), "bt%d", (int)(slot - eos_bt_slots));
    if (!slot->used) {
        eos_config_erase(key);
        return;
    }
    const uint8_t *a = slot->info.address.value;
    snprintf(text, sizeof(text), "%u %02x%02x%02x%02x%02x%02x %u %s", slot->info.address.type,
             a[5], a[4], a[3], a[2], a[1], a[0], slot->info.kinds, slot->info.name);
    eos_config_set(key, text);
}

static void load(void)
{
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) {
        char key[8], text[64];
        snprintf(key, sizeof(key), "bt%d", i);
        if (eos_config_get(key, text, sizeof(text)) != ESP_OK) continue;
        eos_bt_slot_t slot = { .used = true, .info = { .battery = -1 } };
        uint8_t *a = slot.info.address.value;
        int name = 0;
        if (sscanf(text, "%hhu %2hhx%2hhx%2hhx%2hhx%2hhx%2hhx %hhu %n", &slot.info.address.type,
                   &a[5], &a[4], &a[3], &a[2], &a[1], &a[0], &slot.info.kinds, &name) != 8) continue;
        strlcpy(slot.info.name, text + name, sizeof(slot.info.name));
        eos_bt_slots[i] = slot;
    }
}

void eos_bt_disconnected(eos_bt_slot_t *slot)
{
    if (slot->hid) eos_hid_release(slot->hid);
    free(slot->hid);
    slot->hid = NULL;
    slot->info.connected = false;
    slot->info.battery = -1;
}

esp_err_t eos_bt_start(void)
{
    char text[8];
    if (s_lock) return ESP_OK;
    eos_bt_state.enabled = eos_config_get("bluetooth", text, sizeof(text)) == ESP_OK ? strcmp(text, "on") == 0 : ENABLED_AT_FIRST;
    if (eos_config_get("bt_layout", text, sizeof(text)) == ESP_OK) eos_hid_set_azerty(strcmp(text, "qwerty") != 0);
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    load();
    if (!eos_bt_state.enabled) {
        eos_bt_radio_release();
        return ESP_OK;
    }
    esp_err_t err = eos_bt_radio_start();
    eos_bt_state.running = err == ESP_OK;
    return err;
}

void eos_bt_status(eos_bt_status_t *out)
{
    eos_bt_lock();
    *out = eos_bt_state;
    out->connected = 0;
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) out->connected += eos_bt_slots[i].used && eos_bt_slots[i].info.connected;
    eos_bt_unlock();
}

esp_err_t eos_bt_enable(bool enable)
{
    esp_err_t err = eos_config_set("bluetooth", enable ? "on" : "off");
    if (err == ESP_OK) eos_bt_state.enabled = enable;
    return err;
}

size_t eos_bt_saved(eos_bt_device_t out[EOS_BT_MAX_SAVED])
{
    size_t count = 0;
    eos_bt_lock();
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) {
        if (eos_bt_slots[i].used) out[count++] = eos_bt_slots[i].info;
    }
    eos_bt_unlock();
    return count;
}

esp_err_t eos_bt_set_layout(const char *layout)
{
    const bool azerty = strcmp(layout, "azerty") == 0;
    if (!azerty && strcmp(layout, "qwerty") != 0) return ESP_ERR_INVALID_ARG;
    eos_hid_set_azerty(azerty);
    return eos_config_set("bt_layout", layout);
}

const char *eos_bt_layout(void) { return eos_hid_azerty() ? "azerty" : "qwerty"; }

#if !CONFIG_EOS_BOARD_QEMU
esp_err_t eos_bt_simulate(int kind, uint8_t report, const uint8_t *data, size_t size) { return ESP_ERR_NOT_SUPPORTED; }
#endif

#else

esp_err_t eos_bt_simulate(int kind, uint8_t report, const uint8_t *data, size_t size) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t eos_bt_start(void) { return ESP_OK; }
void eos_bt_status(eos_bt_status_t *out) { *out = (eos_bt_status_t){ 0 }; }
esp_err_t eos_bt_enable(bool enable) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t eos_bt_scan(eos_bt_device_t *out, size_t *count) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t eos_bt_connect(const eos_bt_device_t *device) { return ESP_ERR_NOT_SUPPORTED; }
size_t eos_bt_saved(eos_bt_device_t out[EOS_BT_MAX_SAVED]) { return 0; }
esp_err_t eos_bt_forget(const eos_bt_address_t *address) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t eos_bt_set_layout(const char *layout) { return ESP_ERR_NOT_SUPPORTED; }
const char *eos_bt_layout(void) { return "azerty"; }

#endif
