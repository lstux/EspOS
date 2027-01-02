/*
 * The expansion connector of the boards that have one, as drawn in their schematics: the pins in the order of their
 * numbers, two per row.
 */
#include "eos_gpio.h"
#include "sdkconfig.h"

#include <stddef.h>

#define IO(n) { EOS_HEADER_GPIO, n, "IO" #n }
#define NAMED(n, name) { EOS_HEADER_GPIO, n, name }
#define V33 { EOS_HEADER_3V3, -1, "3V3" }
#define V5 { EOS_HEADER_5V, -1, "5V" }
#define GND { EOS_HEADER_GND, -1, "GND" }
#define NC { EOS_HEADER_NC, -1, "NC" }
/* Wired to the radio's chip, the ESP32-C6, not to the ESP32-P4: to flash it from outside */
#define C6(name) { EOS_HEADER_RADIO, -1, name }

#if CONFIG_EOS_BOARD_JC1060P470
/* JP1 of JC1060P470C_I_W_Y-V1.0.pdf (github.com/wegi1/ESP32P4-JC1060P470C-I_W_Y). GPIO45 could switch the SD card's
 * power, through a resistor that is not fitted. */
#define NAME "JP1"
static const eos_header_pin_t PINS[] = {
    V33, V5,    V33, V5,    GND, GND,   IO(1), NC,     IO(2), IO(47),   IO(3), IO(46),   IO(4), IO(45),
    IO(5), GND, IO(20), V33,    IO(32), C6("C6 RXD"),    IO(33), C6("C6 TXD"),
    NAMED(7, "SDA"), C6("C6 IO9"),    NAMED(8, "SCL"), C6("C6 EN"),
};
#elif CONFIG_EOS_BOARD_JC4880P443
/* JP1 of the board's schematic (github.com/ultramcu/guition-jc4880p443c-i-w). GPIO35 is also the BOOT button. */
#define NAME "JP1"
static const eos_header_pin_t PINS[] = {
    V33, V5,    V33, V5,    GND, GND,   IO(52), IO(33),     IO(51), IO(31),     IO(50), IO(30),     IO(49), IO(29),
    NAMED(35, "BOOT"), GND,     IO(34), V33,    IO(32), C6("C6 RXD"),    IO(28), C6("C6 TXD"),
    NAMED(7, "SDA"), C6("C6 IO9"),    NAMED(8, "SCL"), C6("C6 EN"),
};
#elif CONFIG_EOS_BOARD_QEMU
/* Not a real one: for the tests */
#define NAME "J1"
static const eos_header_pin_t PINS[] = { V33, V5, GND, GND, IO(26), IO(25), NAMED(6, "FLASH"), NC };
#endif

const eos_header_pin_t *eos_gpio_header(int *count, const char **name)
{
#ifdef NAME
    *count = sizeof(PINS) / sizeof(PINS[0]);
    *name = NAME;
    return PINS;
#else
    *count = 0;
    *name = NULL;
    return NULL;
#endif
}
