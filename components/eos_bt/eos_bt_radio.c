/*
 * The Bluetooth LE side, with the NimBLE host of ESP-IDF. A task does one thing at a time: a search, a pairing, or
 * finding out what a device that just connected can send. In between, the radio waits for the saved devices.
 */
#include "eos_bt_priv.h"

#include <stdlib.h>
#include <string.h>
#include "sdkconfig.h"
#if CONFIG_BT_CONTROLLER_ENABLED
#include "esp_bt.h"
#else
#include "esp_hosted.h"
#include "esp_hosted_bt_host_stack.h"
#endif
#include "esp_check.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

#define SCAN_MS 7000
#define CONNECT_MS 15000
#define PAIRING_MS 45000        /* time to type a code */
#define REQUEST_MS 8000
#define MAX_FOUND 16
#define MAX_CHARACTERISTICS 24
#define MAX_REPORTS 12
#define MAX_MAPS 2
#define MAX_MAP_SIZE 1024
#define MAX_REPORT_SIZE 64

enum { UUID_HID = 0x1812, UUID_BATTERY = 0x180F };
enum { UUID_NAME = 0x2A00, UUID_BATTERY_LEVEL = 0x2A19, UUID_REPORT_MAP = 0x2A4B, UUID_REPORT = 0x2A4D };
enum { UUID_NOTIFICATIONS = 0x2902, UUID_REPORT_REFERENCE = 0x2908 };

typedef enum { DO_SCAN, DO_CONNECT, DO_FORGET, DO_SETUP, DO_WAIT } action_t;
typedef struct { action_t action; eos_bt_device_t device; uint16_t connection; } request_t;

/* Which report a notification carries */
typedef struct { uint16_t connection, handle, report; bool battery; } source_t;

static const char *TAG = "eos_bt";
static QueueHandle_t s_requests;
static SemaphoreHandle_t s_done;        /* the end of a Bluetooth procedure, with its result in s_result */
static SemaphoreHandle_t s_scan_done, s_scan_free;
static volatile int s_result;
static uint8_t s_own_address;
static volatile bool s_cancelling;
static volatile uint16_t s_current = BLE_HS_CONN_HANDLE_NONE;      /* the device that is being set up */
static bool s_manual;                   /* the connection under way was asked for by eos_bt_connect() */
static eos_bt_device_t s_wanted;
static eos_bt_device_t *s_found;
static size_t s_found_count;
static source_t s_sources[EOS_BT_MAX_SAVED * MAX_REPORTS];      /* under the lock */

void ble_store_config_init(void);       /* in no header */

static void post(action_t action, uint16_t connection)
{
    const request_t request = { .action = action, .connection = connection };
    xQueueSend(s_requests, &request, 0);
}

static void finish(int result)
{
    s_result = result;
    xSemaphoreGive(s_done);
}

/* Starts a procedure, which returns 0, and waits for finish(). An end that came too late for the last one is dropped. */
#define RUN(procedure, ms) (xSemaphoreTake(s_done, 0), wait_done((procedure), (ms)))

static int wait_done(int started, uint32_t ms)
{
    if (started != 0) return started;
    return xSemaphoreTake(s_done, pdMS_TO_TICKS(ms)) == pdTRUE ? s_result : BLE_HS_ETIMEOUT;
}

static ble_addr_t to_nimble(const eos_bt_address_t *address)
{
    ble_addr_t out = { .type = address->type };
    memcpy(out.val, address->value, sizeof(out.val));
    return out;
}

static eos_bt_address_t from_nimble(const ble_addr_t *address)
{
    eos_bt_address_t out = { .type = address->type };
    memcpy(out.value, address->val, sizeof(out.value));
    return out;
}

/* ---- Search ---- */

static uint8_t kind_of_appearance(uint16_t appearance)
{
    switch (appearance) {
        case 0x03C1: return EOS_BT_KEYBOARD;
        case 0x03C2: return EOS_BT_MOUSE;
        case 0x03C3: case 0x03C4: return EOS_BT_GAMEPAD;
        default: return 0;
    }
}

static void on_advertisement(const struct ble_gap_disc_desc *report)
{
    struct ble_hs_adv_fields fields;
    if (!s_found || ble_hs_adv_parse_fields(&fields, report->data, report->length_data) != 0) return;
    const eos_bt_address_t address = from_nimble(&report->addr);
    eos_bt_device_t *device = NULL;
    for (size_t i = 0; i < s_found_count; i++) {
        if (memcmp(&s_found[i].address, &address, sizeof(address)) == 0) device = &s_found[i];
    }
    if (!device) {
        /* Phones, sensors and the like are not shown */
        bool is_input = fields.appearance_is_present && fields.appearance >> 6 == 0x0F;
        for (int i = 0; i < fields.num_uuids16; i++) is_input |= ble_uuid_u16(&fields.uuids16[i].u) == UUID_HID;
        if (!is_input || s_found_count == MAX_FOUND) return;
        device = &s_found[s_found_count++];
        *device = (eos_bt_device_t){ .address = address, .battery = -1 };
    }
    device->rssi = report->rssi;
    if (fields.appearance_is_present) device->kinds |= kind_of_appearance(fields.appearance);
    if (fields.name_len > 0) {
        const size_t len = fields.name_len < EOS_BT_NAME_SIZE ? fields.name_len : EOS_BT_NAME_SIZE - 1;
        memcpy(device->name, fields.name, len);
        device->name[len] = '\0';
    }
}

/* ---- Events of the host's task ---- */

static void on_notification(uint16_t connection, uint16_t handle, const struct os_mbuf *data)
{
    uint8_t report[MAX_REPORT_SIZE];
    uint16_t size = 0;
    if (ble_hs_mbuf_to_flat(data, report, sizeof(report), &size) != 0 && size == 0) return;
    eos_bt_lock();
    for (size_t i = 0; i < sizeof(s_sources) / sizeof(s_sources[0]); i++) {
        const source_t *source = &s_sources[i];
        if (source->handle != handle || source->connection != connection) continue;
        for (int s = 0; s < EOS_BT_MAX_SAVED; s++) {
            eos_bt_slot_t *slot = &eos_bt_slots[s];
            if (!slot->used || !slot->info.connected || slot->connection != connection) continue;
            if (source->battery) slot->info.battery = size && report[0] <= 100 ? report[0] : -1;
            else if (slot->hid) eos_hid_report(slot->hid, source->report, report, size);
        }
    }
    eos_bt_unlock();
}

static void on_disconnect(uint16_t connection)
{
    eos_bt_lock();
    for (size_t i = 0; i < sizeof(s_sources) / sizeof(s_sources[0]); i++) {
        if (s_sources[i].handle && s_sources[i].connection == connection) s_sources[i] = (source_t){ 0 };
    }
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) {
        if (eos_bt_slots[i].used && eos_bt_slots[i].info.connected && eos_bt_slots[i].connection == connection) eos_bt_disconnected(&eos_bt_slots[i]);
    }
    eos_bt_unlock();
    if (connection == s_current) finish(BLE_HS_ENOTCONN);       /* what the task waits for won't come */
    post(DO_WAIT, 0);
}

static void show_passkey(uint16_t connection)
{
    struct ble_sm_io io = { .action = BLE_SM_IOACT_DISP, .passkey = 100000 + esp_random() % 900000 };
    eos_bt_lock();
    eos_bt_state.passkey = io.passkey;
    eos_bt_unlock();
    ble_sm_inject_io(connection, &io);
}

static int on_gap(struct ble_gap_event *event, void *arg)
{
    struct ble_gap_conn_desc connection;
    switch (event->type) {
        case BLE_GAP_EVENT_DISC:
            on_advertisement(&event->disc);
            break;
        case BLE_GAP_EVENT_DISC_COMPLETE:
            finish(0);
            break;
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) post(DO_SETUP, event->connect.conn_handle);
            else if (s_cancelling) finish(0);
            else post(DO_SETUP, BLE_HS_CONN_HANDLE_NONE);
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            on_disconnect(event->disconnect.conn.conn_handle);
            break;
        case BLE_GAP_EVENT_ENC_CHANGE:
            if (event->enc_change.conn_handle == s_current) finish(event->enc_change.status);
            break;
        case BLE_GAP_EVENT_NOTIFY_RX:
            on_notification(event->notify_rx.conn_handle, event->notify_rx.attr_handle, event->notify_rx.om);
            break;
        case BLE_GAP_EVENT_PASSKEY_ACTION:
            if (event->passkey.params.action == BLE_SM_IOACT_DISP) show_passkey(event->passkey.conn_handle);
            break;
        case BLE_GAP_EVENT_REPEAT_PAIRING:
            /* The device was reset, or paired with something else since: the old keys are no good */
            if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &connection) != 0) return BLE_GAP_REPEAT_PAIRING_IGNORE;
            ble_store_util_delete_peer(&connection.peer_id_addr);
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        default:
            break;
    }
    return 0;
}

/* ---- What a device offers. The answers go here, as they can come after the task gave up waiting. ---- */

typedef struct { uint16_t start, end; } range_t;
typedef struct { uint16_t definition, value, uuid; uint8_t properties; } characteristic_t;

static range_t s_services[MAX_MAPS];
static int s_service_count;
static characteristic_t s_characteristics[MAX_CHARACTERISTICS];
static int s_characteristic_count;
static uint16_t s_notifications, s_reference;       /* descriptors of a report */
static uint8_t *s_value;                            /* MAX_MAP_SIZE */
static size_t s_value_size;

static int on_service(uint16_t connection, const struct ble_gatt_error *error, const struct ble_gatt_svc *service, void *arg)
{
    if (error->status != 0) finish(error->status == BLE_HS_EDONE ? 0 : error->status);
    else if (s_service_count < MAX_MAPS) s_services[s_service_count++] = (range_t){ service->start_handle, service->end_handle };
    return 0;
}

static int on_characteristic(uint16_t connection, const struct ble_gatt_error *error, const struct ble_gatt_chr *c, void *arg)
{
    if (error->status != 0) {
        finish(error->status == BLE_HS_EDONE ? 0 : error->status);
    } else if (s_characteristic_count < MAX_CHARACTERISTICS) {
        s_characteristics[s_characteristic_count++] = (characteristic_t){ c->def_handle, c->val_handle, ble_uuid_u16(&c->uuid.u), c->properties };
    }
    return 0;
}

static int on_descriptor(uint16_t connection, const struct ble_gatt_error *error, uint16_t value, const struct ble_gatt_dsc *descriptor, void *arg)
{
    if (error->status != 0) {
        finish(error->status == BLE_HS_EDONE ? 0 : error->status);
        return 0;
    }
    const uint16_t uuid = ble_uuid_u16(&descriptor->uuid.u);
    if (uuid == UUID_NOTIFICATIONS) s_notifications = descriptor->handle;
    if (uuid == UUID_REPORT_REFERENCE) s_reference = descriptor->handle;
    return 0;
}

/* For a value read at once or in several parts, and for a write */
static int on_value(uint16_t connection, const struct ble_gatt_error *error, struct ble_gatt_attr *attribute, void *arg)
{
    const bool in_parts = arg != NULL;
    if (error->status == 0 && attribute && attribute->om) {
        uint16_t size = 0;
        ble_hs_mbuf_to_flat(attribute->om, s_value + s_value_size, MAX_MAP_SIZE - s_value_size, &size);
        s_value_size += size;
        if (in_parts) return 0;         /* called again, up to BLE_HS_EDONE */
        finish(0);
        return BLE_HS_EDONE;            /* one is enough when reading by UUID */
    }
    finish(error->status == BLE_HS_EDONE ? 0 : error->status);
    return 0;
}

static int read_value(uint16_t connection, uint16_t handle)
{
    s_value_size = 0;
    return RUN(ble_gattc_read(connection, handle, on_value, NULL), REQUEST_MS);
}

static int find_services(uint16_t connection, uint16_t uuid)
{
    const ble_uuid16_t id = BLE_UUID16_INIT(uuid);
    s_service_count = 0;
    return RUN(ble_gattc_disc_svc_by_uuid(connection, &id.u, on_service, NULL), REQUEST_MS);
}

static int find_characteristics(uint16_t connection, range_t service)
{
    s_characteristic_count = 0;
    return RUN(ble_gattc_disc_all_chrs(connection, service.start, service.end, on_characteristic, NULL), REQUEST_MS);
}

static int find_descriptors(uint16_t connection, range_t service, int index)
{
    const uint16_t end = index + 1 < s_characteristic_count ? s_characteristics[index + 1].definition - 1 : service.end;
    s_notifications = s_reference = 0;
    if (end <= s_characteristics[index].value) return 0;
    return RUN(ble_gattc_disc_all_dscs(connection, s_characteristics[index].value, end, on_descriptor, NULL), REQUEST_MS);
}

static bool add_source(source_t source)
{
    bool added = false;
    eos_bt_lock();
    for (size_t i = 0; !added && i < sizeof(s_sources) / sizeof(s_sources[0]); i++) {
        if (s_sources[i].handle) continue;
        s_sources[i] = source;
        added = true;
    }
    eos_bt_unlock();
    return added;
}

/* Asks to be told of each change */
static int subscribe(source_t source)
{
    static const uint8_t on[] = { 1, 0 };
    if (!s_notifications || !add_source(source)) return 0;
    return RUN(ble_gattc_write_flat(source.connection, s_notifications, on, sizeof(on), on_value, NULL), REQUEST_MS);
}

static int read_hid_service(uint16_t connection, uint8_t number, range_t service, eos_hid_t *hid)
{
    int err = find_characteristics(connection, service);
    for (int i = 0; err == 0 && i < s_characteristic_count; i++) {
        const characteristic_t c = s_characteristics[i];
        if (c.uuid == UUID_REPORT_MAP) {
            s_value_size = 0;
            err = RUN(ble_gattc_read_long(connection, c.value, 0, on_value, s_value), REQUEST_MS);
            if (err == 0) eos_hid_parse(hid, number, s_value, s_value_size);
        } else if (c.uuid == UUID_REPORT && c.properties & BLE_GATT_CHR_PROP_NOTIFY) {
            err = find_descriptors(connection, service, i);
            if (err != 0 || !s_reference) continue;
            const uint16_t notifications = s_notifications;
            err = read_value(connection, s_reference);
            if (err != 0 || s_value_size < 2 || s_value[1] != 1) continue;      /* 1: input */
            s_notifications = notifications;
            err = subscribe((source_t){ .connection = connection, .handle = c.value, .report = number << 8 | s_value[0] });
        }
    }
    return err;
}

static int read_battery(uint16_t connection, int8_t *level)
{
    int err = find_services(connection, UUID_BATTERY);
    if (err != 0 || s_service_count == 0) return err;
    const range_t service = s_services[0];
    err = find_characteristics(connection, service);
    for (int i = 0; err == 0 && i < s_characteristic_count; i++) {
        if (s_characteristics[i].uuid != UUID_BATTERY_LEVEL) continue;
        const characteristic_t c = s_characteristics[i];
        err = read_value(connection, c.value);
        if (err == 0 && s_value_size && s_value[0] <= 100) *level = s_value[0];
        if (c.properties & BLE_GATT_CHR_PROP_NOTIFY && find_descriptors(connection, service, i) == 0) {
            subscribe((source_t){ .connection = connection, .handle = c.value, .battery = true });
        }
        break;
    }
    return 0;           /* not worth losing the device */
}

static void read_name(uint16_t connection, char *name)
{
    const ble_uuid16_t id = BLE_UUID16_INIT(UUID_NAME);
    s_value_size = 0;
    if (RUN(ble_gattc_read_by_uuid(connection, 1, 0xFFFF, &id.u, on_value, NULL), REQUEST_MS) != 0) return;
    const size_t len = s_value_size < EOS_BT_NAME_SIZE ? s_value_size : EOS_BT_NAME_SIZE - 1;
    memcpy(name, s_value, len);
    name[len] = '\0';
}

/* ---- The task ---- */

static void end_connecting(eos_bt_error_t error)
{
    eos_bt_lock();
    eos_bt_state.error = error;
    eos_bt_state.connecting = false;
    eos_bt_state.passkey = 0;
    eos_bt_unlock();
    s_manual = false;
}

/* Whether it is the device given to eos_bt_connect(), or a saved one that came back */
static bool is_wanted(uint16_t handle)
{
    struct ble_gap_conn_desc connection;
    if (!s_manual || handle == BLE_HS_CONN_HANDLE_NONE) return s_manual;
    const ble_addr_t wanted = to_nimble(&s_wanted.address);
    return ble_gap_conn_find(handle, &connection) != 0 || ble_addr_cmp(&connection.peer_ota_addr, &wanted) == 0
        || ble_addr_cmp(&connection.peer_id_addr, &wanted) == 0;
}

static eos_bt_error_t set_up(uint16_t handle, bool wanted)
{
    struct ble_gap_conn_desc connection;
    if (handle == BLE_HS_CONN_HANDLE_NONE || ble_gap_conn_find(handle, &connection) != 0) return EOS_BT_ERROR_UNREACHABLE;
    if (!connection.sec_state.encrypted && RUN(ble_gap_security_initiate(handle), PAIRING_MS) != 0) return EOS_BT_ERROR_PAIRING;
    /* Pairing can reveal the lasting address of a device that hides it */
    if (ble_gap_conn_find(handle, &connection) != 0 || !connection.sec_state.encrypted) return EOS_BT_ERROR_PAIRING;
    const eos_bt_address_t address = from_nimble(&connection.peer_id_addr);
    ble_gattc_exchange_mtu(handle, NULL, NULL);     /* faster when it works */

    eos_hid_t *hid = calloc(1, sizeof(*hid));
    if (!hid) return EOS_BT_ERROR_UNREACHABLE;
    int8_t battery = -1;
    range_t services[MAX_MAPS];
    int err = find_services(handle, UUID_HID);
    const int count = s_service_count;
    memcpy(services, s_services, sizeof(services));
    for (int i = 0; err == 0 && i < count; i++) err = read_hid_service(handle, i, services[i], hid);
    if (err == 0 && hid->kinds) err = read_battery(handle, &battery);
    char name[EOS_BT_NAME_SIZE] = "";
    if (wanted) strlcpy(name, s_wanted.name, sizeof(name));
    if (err == 0 && wanted && !name[0]) read_name(handle, name);
    if (err != 0 || !hid->kinds) {
        ESP_LOGW(TAG, "%s: result %d, %u fields", name, err, (unsigned)hid->field_count);
        free(hid);
        return err ? EOS_BT_ERROR_UNREACHABLE : EOS_BT_ERROR_NOT_SUPPORTED;
    }

    eos_bt_lock();
    eos_bt_slot_t *slot = ble_gap_conn_find(handle, NULL) == 0 ? wanted ? eos_bt_slot_for(&address) : eos_bt_find(&address) : NULL;
    if (slot) {
        eos_bt_disconnected(slot);
        slot->hid = hid;
        slot->connection = handle;
        slot->info.connected = true;
        slot->info.battery = battery;
        slot->info.kinds = hid->kinds;
        if (name[0]) strlcpy(slot->info.name, name, sizeof(slot->info.name));
        if (wanted) eos_bt_store(slot);
    }
    eos_bt_unlock();
    if (!slot) free(hid);
    return slot ? EOS_BT_ERROR_NONE : EOS_BT_ERROR_UNREACHABLE;
}

/* Stops waiting for the saved devices, as the radio does one thing at a time */
static void stop_waiting(void)
{
    if (!ble_gap_conn_active()) return;
    s_cancelling = true;
    RUN(ble_gap_conn_cancel(), 2000);
    s_cancelling = false;
}

static void wait_for_saved(void)
{
    static const struct ble_gap_conn_params params = {
        .scan_itvl = 160, .scan_window = 48,            /* listens 30 % of the time, to leave some to WiFi */
        .itvl_min = 12, .itvl_max = 24, .latency = 0, .supervision_timeout = 400,
    };
    ble_addr_t absent[EOS_BT_MAX_SAVED];
    int count = 0, connected = 0;
    eos_bt_lock();
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) {
        if (!eos_bt_slots[i].used) continue;
        if (eos_bt_slots[i].info.connected) connected++;
        else absent[count++] = to_nimble(&eos_bt_slots[i].info.address);
    }
    eos_bt_unlock();
    stop_waiting();
    if (count == 0 || connected >= CONFIG_BT_NIMBLE_MAX_CONNECTIONS || ble_gap_wl_set(absent, count) != 0) return;
    const int err = ble_gap_connect(s_own_address, NULL, BLE_HS_FOREVER, &params, on_gap, NULL);
    if (err != 0) ESP_LOGW(TAG, "can't wait for the devices: %d", err);
}

static void scan(void)
{
    const struct ble_gap_disc_params params = { .itvl = 160, .window = 80, .filter_duplicates = 0 };
    stop_waiting();
    if (RUN(ble_gap_disc(s_own_address, SCAN_MS, &params, on_gap, NULL), SCAN_MS + 3000) != 0) ble_gap_disc_cancel();
    xSemaphoreGive(s_scan_done);
}

static void start_connecting(const eos_bt_device_t *device)
{
    stop_waiting();
    s_manual = true;
    s_wanted = *device;
    const ble_addr_t address = to_nimble(&device->address);
    if (ble_gap_connect(s_own_address, &address, CONNECT_MS, NULL, on_gap, NULL) != 0) {
        end_connecting(EOS_BT_ERROR_UNREACHABLE);
        wait_for_saved();
    }
}

static void forget(const eos_bt_address_t *address)
{
    const ble_addr_t peer = to_nimble(address);
    uint16_t connection = BLE_HS_CONN_HANDLE_NONE;
    eos_bt_lock();
    eos_bt_slot_t *slot = eos_bt_find(address);
    if (slot) {
        if (slot->info.connected) connection = slot->connection;
        eos_bt_disconnected(slot);
        slot->used = false;
        eos_bt_store(slot);
    }
    eos_bt_unlock();
    if (connection != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    stop_waiting();
    ble_store_util_delete_peer(&peer);
}

static void radio_task(void *arg)
{
    request_t request;
    while (true) {
        xQueueReceive(s_requests, &request, portMAX_DELAY);
        switch (request.action) {
            case DO_SCAN: scan(); break;
            case DO_FORGET: forget(&request.device.address); break;
            case DO_CONNECT:
                start_connecting(&request.device);
                continue;           /* DO_SETUP comes next */
            case DO_SETUP: {
                const bool wanted = is_wanted(request.connection);
                s_current = request.connection;
                const eos_bt_error_t error = set_up(request.connection, wanted);
                s_current = BLE_HS_CONN_HANDLE_NONE;
                if (error != EOS_BT_ERROR_NONE) {
                    if (request.connection != BLE_HS_CONN_HANDLE_NONE) ble_gap_terminate(request.connection, BLE_ERR_REM_USER_CONN_TERM);
                    if (!wanted) vTaskDelay(pdMS_TO_TICKS(2000));       /* it would come back at once */
                }
                if (wanted) end_connecting(error);
                if (s_manual) continue;
                break;
            }
            case DO_WAIT:
                /* A connection that was asked for is still under way */
                if (s_manual) continue;
                break;
        }
        wait_for_saved();
    }
}

/* ---- Start ---- */

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &s_own_address);
    post(DO_WAIT, 0);
}

static void host_task(void *arg)
{
    nimble_port_run();
    nimble_port_freertos_deinit();
}

#if CONFIG_BT_CONTROLLER_ENABLED
void eos_bt_radio_release(void) { esp_bt_mem_release(ESP_BT_MODE_BTDM); }
static esp_err_t start_controller(void) { return ESP_OK; }      /* nimble_port_init() does it */
#else
void eos_bt_radio_release(void) {}

/* The radio is in another chip, that WiFi has already started */
static esp_err_t start_controller(void)
{
    esp_err_t err = esp_hosted_connect_to_slave();
    if (err != ESP_OK) return err;
    esp_hosted_bt_host_stack_cfg_t config = ESP_HOSTED_BT_HOST_STACK_CONFIG_DEFAULT();
    return esp_hosted_bt_host_stack_setup(&config);
}
#endif

esp_err_t eos_bt_radio_start(void)
{
    s_requests = xQueueCreate(8, sizeof(request_t));
    s_done = xSemaphoreCreateBinary();
    s_scan_done = xSemaphoreCreateBinary();
    s_scan_free = xSemaphoreCreateMutex();
    s_value = malloc(MAX_MAP_SIZE);
    ESP_RETURN_ON_FALSE(s_requests && s_done && s_scan_done && s_scan_free && s_value, ESP_ERR_NO_MEM, TAG, "memory");
    ESP_RETURN_ON_ERROR(start_controller(), TAG, "controller");
    ESP_RETURN_ON_ERROR(nimble_port_init(), TAG, "NimBLE");
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    /* A keyboard can be asked to type the code that EspOS shows. The others pair without one. */
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    ESP_RETURN_ON_FALSE(xTaskCreate(radio_task, "bluetooth", 4096, NULL, 5, NULL) == pdPASS, ESP_ERR_NO_MEM, TAG, "task");
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

/* ---- For the interface and the shell ---- */

static int closest_first(const void *a, const void *b) { return ((const eos_bt_device_t *)b)->rssi - ((const eos_bt_device_t *)a)->rssi; }

esp_err_t eos_bt_scan(eos_bt_device_t *out, size_t *count)
{
    if (!eos_bt_state.running) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_scan_free, 0) != pdTRUE) return ESP_ERR_INVALID_STATE;
    eos_bt_device_t *found = calloc(MAX_FOUND, sizeof(*found));
    esp_err_t err = found ? ESP_OK : ESP_ERR_NO_MEM;
    if (found) {
        s_found_count = 0;
        s_found = found;
        xSemaphoreTake(s_scan_done, 0);
        const request_t request = { .action = DO_SCAN };
        if (xQueueSend(s_requests, &request, 0) != pdTRUE) err = ESP_ERR_NO_MEM;
        else xSemaphoreTake(s_scan_done, portMAX_DELAY);
        s_found = NULL;
        if (err == ESP_OK) {
            qsort(found, s_found_count, sizeof(*found), closest_first);
            if (*count > s_found_count) *count = s_found_count;
            memcpy(out, found, *count * sizeof(*out));
        }
        free(found);
    }
    xSemaphoreGive(s_scan_free);
    return err;
}

static esp_err_t send(action_t action, const eos_bt_device_t *device)
{
    const request_t request = { .action = action, .device = *device };
    return xQueueSend(s_requests, &request, pdMS_TO_TICKS(100)) == pdTRUE ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t eos_bt_connect(const eos_bt_device_t *device)
{
    if (!eos_bt_state.running) return ESP_ERR_INVALID_STATE;
    eos_bt_lock();
    int free_slots = 0;
    for (int i = 0; i < EOS_BT_MAX_SAVED; i++) free_slots += !eos_bt_slots[i].used;
    const bool full = !free_slots && !eos_bt_find(&device->address), busy = eos_bt_state.connecting;
    if (!full && !busy) {
        eos_bt_state.connecting = true;
        eos_bt_state.error = EOS_BT_ERROR_NONE;
    }
    eos_bt_unlock();
    if (full) return ESP_ERR_NO_MEM;
    if (busy) return ESP_ERR_INVALID_STATE;
    esp_err_t err = send(DO_CONNECT, device);
    if (err != ESP_OK) eos_bt_state.connecting = false;
    return err;
}

esp_err_t eos_bt_forget(const eos_bt_address_t *address)
{
    if (!eos_bt_state.running) return ESP_ERR_INVALID_STATE;
    const eos_bt_device_t device = { .address = *address };
    return send(DO_FORGET, &device);
}
