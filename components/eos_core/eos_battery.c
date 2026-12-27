#include "eos.h"
#include "eos_battery_curve.h"
#include "eos_board.h"

#include "driver/i2c_master.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "sdkconfig.h"
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#endif

/* ---- Voltage, behind a divider ---- */

#define SAMPLES 16
#define MISSING_MV 2500         /* below, nothing is connected */
#define EXTERNAL_MV 4300        /* above, it is not a lithium cell that is measured */

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED && !CONFIG_EOS_BOARD_QEMU     /* the emulator of the ESP32-S3 waits for ever on the converter */
static bool start_adc(adc_oneshot_unit_handle_t *unit, adc_cali_handle_t *calibration, adc_channel_t *channel)
{
    adc_unit_t id;
    if (adc_oneshot_io_to_channel(eos_board()->battery.adc_pin, &id, channel) != ESP_OK) return false;
    const adc_oneshot_unit_init_cfg_t unit_config = { .unit_id = id };
    const adc_oneshot_chan_cfg_t channel_config = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    const adc_cali_curve_fitting_config_t calibration_config = {
        .unit_id = id, .chan = *channel, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12,
    };
    return adc_oneshot_new_unit(&unit_config, unit) == ESP_OK
        && adc_oneshot_config_channel(*unit, *channel, &channel_config) == ESP_OK
        && adc_cali_create_scheme_curve_fitting(&calibration_config, calibration) == ESP_OK;
}

/* A computer is seen through the USB port of the chip. A charger is only seen if it raises the voltage. */
static bool on_usb_power(int mv)
{
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    if (usb_serial_jtag_is_connected()) return true;
#endif
    return mv > EXTERNAL_MV;
}

static bool read_adc(eos_battery_t *out)
{
    static enum { NEW, READY, FAILED } state;
    static adc_oneshot_unit_handle_t unit;
    static adc_cali_handle_t calibration;
    static adc_channel_t channel;
    static int average;
    static bool was_external;
    if (state == NEW) state = start_adc(&unit, &calibration, &channel) ? READY : FAILED;
    if (state == FAILED) return false;

    int sum = 0;
    for (int i = 0; i < SAMPLES; i++) {
        int raw, mv;
        if (adc_oneshot_read(unit, channel, &raw) != ESP_OK || adc_cali_raw_to_voltage(calibration, raw, &mv) != ESP_OK) return false;
        sum += mv;
    }
    const eos_board_t *board = eos_board();
    const int mv = sum / SAMPLES * (board->battery.upper + board->battery.lower) / board->battery.lower;
    /* A board with a charging signal keeps its estimate while it charges */
    const bool external = !board->expander.present && on_usb_power(mv);
    if (external != was_external) average = 0;      /* the two voltages have nothing in common */
    was_external = external;
    average = average ? (average * 7 + mv) / 8 : mv;
    if (average < MISSING_MV) return false;
    out->mv = average;
    out->percent = external ? -1 : eos_battery_percent(average);
    bool high = true;
    out->charging = board->expander.present && eos_board_expander_get(board->expander.charging, &high) == ESP_OK && !high;
    return true;
}
#else
static bool read_adc(eos_battery_t *out) { return false; }
#endif

/* ---- IP5306, the power chip of the M5Stack. Some of them don't answer on I2C. ---- */

#define IP5306_ADDRESS 0x75
#define TIMEOUT_MS 20

static bool read_ip5306(eos_battery_t *out)
{
    static i2c_master_dev_handle_t device;
    if (!device) {
        static bool tried;
        i2c_master_bus_handle_t bus;
        if (tried || eos_board_i2c(&bus) != ESP_OK) return false;
        tried = true;
        const i2c_device_config_t config = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = IP5306_ADDRESS, .scl_speed_hz = 100000,
        };
        if (i2c_master_probe(bus, IP5306_ADDRESS, TIMEOUT_MS) != ESP_OK || i2c_master_bus_add_device(bus, &config, &device) != ESP_OK) return false;
    }
    /* As in M5Stack's own library (src/utility/Power.cpp) */
    const uint8_t level_register = 0x78, state_register = 0x70;
    uint8_t level, state;
    if (i2c_master_transmit_receive(device, &level_register, 1, &level, 1, TIMEOUT_MS) != ESP_OK) return false;
    if (i2c_master_transmit_receive(device, &state_register, 1, &state, 1, TIMEOUT_MS) != ESP_OK) return false;
    switch (level & 0xF0) {
        case 0x00: out->percent = 100; break;
        case 0x80: out->percent = 75; break;
        case 0xC0: out->percent = 50; break;
        case 0xE0: out->percent = 25; break;
        default: out->percent = 0; break;
    }
    out->charging = state & 0x08;
    out->mv = 0;
    return true;
}

bool eos_battery(eos_battery_t *out)
{
    switch (eos_board()->battery.kind) {
        case EOS_BATTERY_ADC: return read_adc(out);
        case EOS_BATTERY_IP5306: return read_ip5306(out);
        case EOS_BATTERY_QEMU: *out = (eos_battery_t){ .percent = 62 }; return true;
        default: return false;
    }
}
