#include "eos_hid.h"
#include "eos_input.h"

#include <string.h>

/* Usage pages and usages, from the "HID Usage Tables" of usb.org */
enum { PAGE_DESKTOP = 0x01, PAGE_KEYS = 0x07, PAGE_BUTTONS = 0x09, PAGE_CONSUMER = 0x0C };
enum { USAGE_MOUSE = 0x02, USAGE_JOYSTICK = 0x04, USAGE_GAMEPAD = 0x05, USAGE_KEYBOARD = 0x06, USAGE_KEYPAD = 0x07 };
enum { USAGE_X = 0x30, USAGE_Y = 0x31, USAGE_WHEEL = 0x38, USAGE_HAT = 0x39 };
enum { KEY_CAPS_LOCK = 0x39, KEY_CTRL = 0xE0, KEY_SHIFT = 0xE1, KEY_ALT = 0xE2, KEY_GUI = 0xE3, KEY_ALT_GR = 0xE6 };

/* ---- Descriptor ---- */

#define MAX_USAGES 24
#define MAX_REPORTS 12
#define MAX_PUSHED 2

typedef struct { uint16_t page; int32_t min, max; uint32_t size, count; uint8_t id; } globals_t;

static uint8_t kind_of(uint32_t usage)
{
    switch (usage) {
        case PAGE_DESKTOP << 16 | USAGE_MOUSE: return EOS_HID_MOUSE;
        case PAGE_DESKTOP << 16 | USAGE_JOYSTICK: case PAGE_DESKTOP << 16 | USAGE_GAMEPAD: return EOS_HID_GAMEPAD;
        case PAGE_DESKTOP << 16 | USAGE_KEYBOARD: case PAGE_DESKTOP << 16 | USAGE_KEYPAD: return EOS_HID_KEYBOARD;
        default: return 0;
    }
}

static bool is_useful(uint16_t page, uint16_t usage)
{
    if (page == PAGE_DESKTOP) return usage == USAGE_X || usage == USAGE_Y || usage == USAGE_WHEEL || usage == USAGE_HAT;
    return page == PAGE_KEYS || page == PAGE_BUTTONS || page == PAGE_CONSUMER;
}

static void add_field(eos_hid_t *hid, eos_hid_field_t field)
{
    if (!is_useful(field.page, field.usage) || field.size == 0 || field.size > 32 || field.count == 0) return;
    if (hid->field_count == EOS_HID_FIELDS) return;
    hid->fields[hid->field_count++] = field;
    hid->kinds |= field.kind;
}

bool eos_hid_parse(eos_hid_t *hid, uint8_t number, const uint8_t *data, size_t size)
{
    globals_t g = { 0 }, pushed[MAX_PUSHED];
    size_t pushed_count = 0;
    uint32_t usages[MAX_USAGES], usage_min = 0, usage_max = 0;
    size_t usage_count = 0;
    bool has_range = false;
    uint8_t kind = 0;
    struct { uint8_t id; uint32_t bits; } reports[MAX_REPORTS] = { 0 };
    size_t report_count = 0;
    const size_t fields_before = hid->field_count;

    for (size_t i = 0; i < size;) {
        const uint8_t prefix = data[i++];
        if (prefix == 0xFE) {                   /* long item: none is defined */
            if (i >= size) return false;
            i += 2 + data[i];
            continue;
        }
        const size_t length = (prefix & 3) == 3 ? 4 : prefix & 3;
        if (i + length > size) return false;
        uint32_t value = 0;
        for (size_t j = 0; j < length; j++) value |= (uint32_t)data[i + j] << (8 * j);
        const int32_t number_value = length == 1 ? (int8_t)value : length == 2 ? (int16_t)value : (int32_t)value;
        i += length;
        const uint32_t usage = length == 4 ? value : (uint32_t)g.page << 16 | value;
        bool is_main = false;
        switch (prefix & 0xFC) {
            case 0x04: g.page = value; break;
            case 0x14: g.min = number_value; break;
            /* Many devices write 255 on one byte: it is only negative when the minimum is */
            case 0x24: g.max = g.min < 0 ? number_value : (int32_t)value; break;
            case 0x74: g.size = value; break;
            case 0x84: g.id = value; break;
            case 0x94: g.count = value; break;
            case 0xA4: if (pushed_count == MAX_PUSHED) return false; pushed[pushed_count++] = g; break;
            case 0xB4: if (pushed_count == 0) return false; g = pushed[--pushed_count]; break;
            case 0x08: if (usage_count < MAX_USAGES) usages[usage_count++] = usage; break;
            case 0x18: usage_min = usage; has_range = true; break;
            case 0x28: usage_max = usage; has_range = true; break;
            case 0xA0:                          /* collection. 1: an application, so a device */
                if (value == 1) kind = usage_count ? kind_of(usages[0]) : 0;
                is_main = true;
                break;
            case 0x90: case 0xB0: case 0xC0: is_main = true; break;     /* output, feature, end of a collection */
            case 0x80: {                        /* input */
                size_t r = 0;
                while (r < report_count && reports[r].id != g.id) r++;
                if (r == MAX_REPORTS || g.count > 1024 || g.size > 64) return false;
                if (r == report_count) reports[report_count++].id = g.id;
                eos_hid_field_t field = {
                    .report = number << 8 | g.id, .bit = reports[r].bits, .size = g.size, .kind = kind,
                    .array = !(value & 2), .relative = value & 4, .min = g.min, .max = g.max,
                };
                reports[r].bits += g.size * g.count;
                if (reports[r].bits > UINT16_MAX) return false;
                is_main = true;
                if (value & 1) break;           /* padding */
                if (field.array || (has_range && usage_count == 0)) {
                    const uint32_t first = has_range ? usage_min : usage_count ? usages[0] : (uint32_t)g.page << 16;
                    field.page = first >> 16;
                    field.usage = first;
                    field.count = g.count;
                    const uint32_t range = usage_max - usage_min + 1;
                    if (!field.array && range < field.count) field.count = range;
                    add_field(hid, field);
                    break;
                }
                for (size_t n = 0; n < g.count && n < usage_count; n++) {
                    field.page = usages[n] >> 16;
                    field.usage = usages[n];
                    field.count = 1;
                    add_field(hid, field);
                    field.bit += g.size;
                }
                break;
            }
            default: break;
        }
        if (is_main) {
            usage_count = 0;
            usage_min = usage_max = 0;
            has_range = false;
        }
    }
    return hid->field_count > fields_before;
}

/* ---- Keyboard ---- */

static bool s_azerty = true;

void eos_hid_set_azerty(bool azerty) { s_azerty = azerty; }
bool eos_hid_azerty(void) { return s_azerty; }

/* For the keys 0x04 to 0x38: alone, then with Shift, then with AltGr. Latin-1, a space where there is nothing. */
#define FIRST_KEY 0x04
#define ACCENT_CIRCUMFLEX 0x01
#define ACCENT_DIAERESIS 0x02
static const char s_french[3][54] = {
    "qbcdefghijkl,noparstuvzxyw&\xE9\"'(-\xE8_\xE7\xE0\r\x1B\b\t )=\x01$**m\xF9\xB2;:!",
    "QBCDEFGHIJKL?NOPARSTUVZXYW1234567890\r\x1B\b\t \xB0+\x02\xA3\xB5\xB5M%~./\xA7",
    "                           ~#{[|`\\^@\r\x1B\b\t ]} \xA4        ",
};
static const char s_american[2][54] = {
    "abcdefghijklmnopqrstuvwxyz1234567890\r\x1B\b\t -=[]\\\\;'`,./",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\r\x1B\b\t _+{}||:\"~<>?",
};

static bool is_letter(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

static eos_key_t with_accent(uint16_t accent, eos_key_t letter)
{
    static const char letters[] = "aeiouAEIOU";
    static const unsigned char circumflex[] = "\xE2\xEA\xEE\xF4\xFB\xC2\xCA\xCE\xD4\xDB", diaeresis[] = "\xE4\xEB\xEF\xF6\xFC\xC4\xCB\xCF\xD6\xDC";
    const char *found = letter < 0x80 && letter ? strchr(letters, letter) : NULL;
    if (!found) return EOS_KEY_NONE;
    return (accent == ACCENT_CIRCUMFLEX ? circumflex : diaeresis)[found - letters];
}

static bool is_down(const eos_hid_t *hid, uint16_t page, uint16_t usage)
{
    for (size_t i = 0; i < hid->pressed_count; i++) {
        if (hid->pressed[i].page == page && hid->pressed[i].usage == usage) return true;
    }
    return false;
}

static eos_key_t special_key(uint16_t usage)
{
    static const eos_key_t navigation[] = {     /* 0x49 to 0x52 */
        EOS_KEY_INSERT, EOS_KEY_HOME, EOS_KEY_PAGE_UP, EOS_KEY_DELETE, EOS_KEY_END, EOS_KEY_PAGE_DOWN,
        EOS_KEY_RIGHT, EOS_KEY_LEFT, EOS_KEY_DOWN, EOS_KEY_UP,
    };
    static const char keypad[] = "/*-+\r1234567890.";       /* 0x54 to 0x63 */
    if (usage >= 0x49 && usage <= 0x52) return navigation[usage - 0x49];
    if (usage >= 0x54 && usage <= 0x63) return keypad[usage - 0x54];
    if (usage == 0x65) return EOS_KEY_SELECT;               /* menu */
    return EOS_KEY_NONE;
}

static void key_down(eos_hid_t *hid, uint16_t usage)
{
    hid->alone = usage == KEY_GUI || usage == KEY_GUI + 4;
    if (usage == KEY_CAPS_LOCK) hid->caps_lock = !hid->caps_lock;
    const bool shift = is_down(hid, PAGE_KEYS, KEY_SHIFT) || is_down(hid, PAGE_KEYS, KEY_SHIFT + 4);
    const bool alt_gr = is_down(hid, PAGE_KEYS, KEY_ALT_GR);
    /* Shortcuts mean nothing here, and must not type their letter */
    if (is_down(hid, PAGE_KEYS, KEY_CTRL) || is_down(hid, PAGE_KEYS, KEY_CTRL + 4) || is_down(hid, PAGE_KEYS, KEY_ALT)) return;

    eos_key_t key = special_key(usage);
    const size_t index = usage - FIRST_KEY;
    if (usage == 0x64) {                        /* next to the left Shift, on European keyboards */
        key = s_azerty ? (shift ? '>' : '<') : (shift ? '|' : '\\');
    } else if (usage >= FIRST_KEY && index < sizeof(s_french[0]) - 1) {
        const char (*layout)[54] = s_azerty ? s_french : s_american;
        const unsigned char plain = layout[0][index];
        const bool upper = shift != (hid->caps_lock && is_letter(plain));
        const unsigned char c = alt_gr && s_azerty ? layout[2][index] : layout[upper][index];
        key = c == ' ' && usage != 0x2C ? EOS_KEY_NONE : c;
    }
    if (key == EOS_KEY_NONE) return;
    if (key == ACCENT_CIRCUMFLEX || key == ACCENT_DIAERESIS) {
        hid->accent = key;
        return;
    }
    if (hid->accent) {
        const uint16_t accent = hid->accent;
        const eos_key_t combined = with_accent(accent, key);
        hid->accent = 0;
        if (combined) key = combined;
        else if (eos_key_is_char(key)) eos_key_send(accent == ACCENT_CIRCUMFLEX ? '^' : 0xA8);
        if (!combined && key == ' ') return;    /* accent, then space: the accent alone */
    }
    eos_key_send(key);
    if (key != EOS_KEY_ENTER && key != EOS_KEY_ESC && key != EOS_KEY_SELECT) eos_key_hold(key);
}

static void key_up(eos_hid_t *hid, uint16_t usage)
{
    if ((usage == KEY_GUI || usage == KEY_GUI + 4) && hid->alone) eos_key_send(EOS_KEY_START);
    if (usage < KEY_CTRL) eos_key_hold(EOS_KEY_NONE);
}

/* ---- Reports ---- */

static int32_t read_value(const uint8_t *data, size_t bit, uint8_t size, bool is_signed)
{
    uint32_t value = 0;
    for (uint8_t i = 0; i < size; i++) value |= (uint32_t)(data[(bit + i) / 8] >> (bit + i) % 8 & 1) << i;
    if (is_signed && size < 32 && value >> (size - 1)) value |= UINT32_MAX << size;
    return value;
}

/* The buttons of Android and Xbox gamepads, which most others copy */
static uint8_t pad_button(uint16_t button)
{
    switch (button) {
        case 1: return EOS_PAD_A;
        case 2: return EOS_PAD_B;
        case 11: return EOS_PAD_SELECT;
        case 12: return EOS_PAD_START;
        default: return 0;
    }
}

static uint8_t hat_directions(int32_t value, int32_t min, int32_t max)
{
    static const uint8_t directions[] = {       /* clockwise, from the top */
        EOS_PAD_UP, EOS_PAD_UP | EOS_PAD_RIGHT, EOS_PAD_RIGHT, EOS_PAD_DOWN | EOS_PAD_RIGHT,
        EOS_PAD_DOWN, EOS_PAD_DOWN | EOS_PAD_LEFT, EOS_PAD_LEFT, EOS_PAD_UP | EOS_PAD_LEFT,
    };
    if (value < min || value > max || value - min > 7) return 0;        /* released */
    return directions[max - min == 3 ? (value - min) * 2 : value - min];
}

static uint8_t stick_directions(const eos_hid_field_t *field, int32_t value)
{
    const int64_t range = (int64_t)field->max - field->min;
    const int64_t place = ((int64_t)value - field->min) * 100;
    const bool horizontal = field->usage == USAGE_X;
    if (range <= 0) return 0;
    if (place < range * 25) return horizontal ? EOS_PAD_LEFT : EOS_PAD_UP;
    if (place > range * 75) return horizontal ? EOS_PAD_RIGHT : EOS_PAD_DOWN;
    return 0;
}

static void consumer_down(uint16_t usage)
{
    switch (usage) {
        case 0x223: eos_key_send(EOS_KEY_START); break;     /* home */
        case 0x224: eos_key_send(EOS_KEY_BACK); break;
        case 0x1A2: case 0x29F: eos_key_send(EOS_KEY_SELECT); break;    /* list of the apps */
        default: break;
    }
}

void eos_hid_report(eos_hid_t *hid, uint16_t report, const uint8_t *data, size_t size)
{
    struct { uint16_t page, usage; } now[EOS_HID_PRESSED];
    size_t now_count = 0;
    int dx = 0, dy = 0, wheel = 0;
    bool has_pad = false, has_mouse = false, has_stick = false, has_hat = false;
    uint8_t hat = 0, stick = 0;

    for (size_t f = 0; f < hid->field_count; f++) {
        const eos_hid_field_t *field = &hid->fields[f];
        if (field->report != report) continue;
        has_pad |= field->kind == EOS_HID_GAMEPAD;
        has_mouse |= field->kind == EOS_HID_MOUSE;
        for (size_t i = 0; i < field->count; i++) {
            const size_t bit = field->bit + i * field->size;
            if (bit + field->size > size * 8) break;        /* a short report: the rest is 0 */
            int32_t value = read_value(data, bit, field->size, field->min < 0);
            if (field->page == PAGE_DESKTOP) {
                if (field->relative) {
                    if (value > INT16_MAX || value < INT16_MIN) value = 0;
                    if (field->usage == USAGE_X) dx += value;
                    if (field->usage == USAGE_Y) dy += value;
                    if (field->usage == USAGE_WHEEL) wheel += value;
                } else if (field->kind == EOS_HID_GAMEPAD) {
                    has_stick |= field->usage == USAGE_X || field->usage == USAGE_Y;
                    has_hat |= field->usage == USAGE_HAT;
                    if (field->usage == USAGE_HAT) hat |= hat_directions(value, field->min, field->max);
                    if (field->usage == USAGE_X || field->usage == USAGE_Y) stick |= stick_directions(field, value);
                }
                continue;
            }
            uint16_t usage = field->usage + i;
            if (field->array) {
                if (value < field->min || value > field->max) continue;
                usage = field->usage + (value - field->min);
            } else if (!value) {
                continue;
            }
            if (field->page == PAGE_KEYS && usage < FIRST_KEY) {
                if (usage) return;              /* too many keys at once: the keyboard can't tell which */
                continue;
            }
            if (usage && now_count < EOS_HID_PRESSED) {
                now[now_count].page = field->page;
                now[now_count++].usage = usage;
            }
        }
    }

    /* What this report no longer has went up */
    for (size_t i = 0; i < hid->pressed_count;) {
        bool still = hid->pressed[i].report != report;
        for (size_t n = 0; !still && n < now_count; n++) still = now[n].page == hid->pressed[i].page && now[n].usage == hid->pressed[i].usage;
        if (still) {
            i++;
            continue;
        }
        const uint16_t page = hid->pressed[i].page, usage = hid->pressed[i].usage;
        hid->pressed[i] = hid->pressed[--hid->pressed_count];
        if (page == PAGE_KEYS) key_up(hid, usage);
    }
    /* Shift and the like first, as they can come with the letter */
    for (int modifiers = 1; modifiers >= 0; modifiers--) {
        for (size_t n = 0; n < now_count; n++) {
            const bool is_modifier = now[n].page == PAGE_KEYS && now[n].usage >= KEY_CTRL;
            if (is_modifier != modifiers || is_down(hid, now[n].page, now[n].usage) || hid->pressed_count == EOS_HID_PRESSED) continue;
            hid->pressed[hid->pressed_count].report = report;
            hid->pressed[hid->pressed_count].page = now[n].page;
            hid->pressed[hid->pressed_count++].usage = now[n].usage;
            if (now[n].page == PAGE_KEYS) key_down(hid, now[n].usage);
            if (now[n].page == PAGE_CONSUMER) consumer_down(now[n].usage);
        }
    }

    if (has_mouse) {
        uint8_t buttons = 0;
        for (int i = 0; i < 3; i++) buttons |= is_down(hid, PAGE_BUTTONS, i + 1) << i;
        eos_mouse_report(dx, dy, wheel, buttons);
    }
    if (has_pad) {
        if (has_hat) hid->hat = hat;
        if (has_stick) hid->stick = stick;
        uint8_t state = hid->hat | hid->stick;
        for (size_t i = 0; i < hid->pressed_count; i++) {
            if (hid->pressed[i].page == PAGE_BUTTONS) state |= pad_button(hid->pressed[i].usage);
        }
        eos_pad_report(state);
    }
}

void eos_hid_release(eos_hid_t *hid)
{
    hid->pressed_count = 0;
    hid->hat = hid->stick = 0;
    eos_key_hold(EOS_KEY_NONE);
    if (hid->kinds & EOS_HID_GAMEPAD) eos_pad_report(0);
    if (hid->kinds & EOS_HID_MOUSE) eos_mouse_report(0, 0, 0, 0);
}
