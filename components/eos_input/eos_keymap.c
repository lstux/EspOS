/*
 * What the bytes from the keyboard face mean.
 *
 * The codes are those of M5Stack's firmware (github.com/m5stack/FACES-Firmware, KeyBoard.ino): ASCII, except
 * Fn + key (180 to 193) and Alt + key (144 to 178). They depend on the position of the key, not on what
 * is printed on it, hence the "azerty" layout and the user's own changes.
 */
#include "eos_keymap.h"
#include "eos.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CHANGES 32
#define ALT_FIRST 144

typedef struct { uint8_t code; eos_key_t key; } change_t;

static bool s_azerty;
static change_t s_changes[MAX_CHANGES];
static size_t s_change_count;

static const struct { eos_key_t key; const char *name; } s_names[] = {
    { EOS_KEY_BACKSPACE, "backspace" }, { EOS_KEY_TAB, "tab" }, { EOS_KEY_ENTER, "enter" }, { EOS_KEY_ESC, "esc" },
    { ' ', "space" }, { EOS_KEY_DELETE, "delete" }, { EOS_KEY_UP, "up" }, { EOS_KEY_DOWN, "down" },
    { EOS_KEY_LEFT, "left" }, { EOS_KEY_RIGHT, "right" }, { EOS_KEY_HOME, "home" }, { EOS_KEY_END, "end" },
    { EOS_KEY_PAGE_UP, "pageup" }, { EOS_KEY_PAGE_DOWN, "pagedown" }, { EOS_KEY_INSERT, "insert" },
    { EOS_KEY_PREV, "prev" }, { EOS_KEY_OK, "ok" }, { EOS_KEY_NEXT, "next" }, { EOS_KEY_BACK, "back" },
    { EOS_KEY_SELECT, "select" }, { EOS_KEY_START, "start" },
};

const char *eos_key_name(eos_key_t key)
{
    for (size_t i = 0; i < sizeof(s_names) / sizeof(s_names[0]); i++) {
        if (s_names[i].key == key) return s_names[i].name;
    }
    return NULL;
}

eos_key_t eos_key_parse(const char *text)
{
    const unsigned char *u = (const unsigned char *)text;
    if (u[0] >= 0x20 && u[0] < 0x7F && !u[1]) return u[0];
    if ((u[0] == 0xC2 || u[0] == 0xC3) && (u[1] & 0xC0) == 0x80 && !u[2]) return (u[0] & 0x03) << 6 | (u[1] & 0x3F);
    if (strncmp(text, "0x", 2) == 0) {
        char *end;
        long value = strtol(text, &end, 16);
        return end != text + 2 && !*end && value > 0 && value <= EOS_KEY_LAST ? value : EOS_KEY_NONE;
    }
    for (size_t i = 0; i < sizeof(s_names) / sizeof(s_names[0]); i++) {
        if (strcasecmp(s_names[i].name, text) == 0) return s_names[i].key;
    }
    return EOS_KEY_NONE;
}

/* The letter that is printed on an AZERTY keyboard where a QWERTY one has @a c */
static char azerty_letter(char c)
{
    static const char pairs[] = "qaaqwzzwQAAQWZZW";
    for (const char *p = pairs; *p; p += 2) {
        if (p[0] == c) return p[1];
    }
    return c;
}

/* Alt + letter types the French accents, as the face has no other way to */
static eos_key_t alt_key(uint8_t code)
{
    static const char letters[] = "qwertyuiopasdfghjkl\b\0zxcvbnm";
    size_t index = code - ALT_FIRST;
    if (index >= sizeof(letters) - 1) return EOS_KEY_NONE;
    char letter = letters[index];
    if (s_azerty) letter = azerty_letter(letter);
    switch (letter) {
        case 'a': return 0xE0;      /* à */
        case 'z': return 0xE2;      /* â */
        case 'e': return 0xE9;      /* é */
        case 'r': return 0xE8;      /* è */
        case 't': return 0xEA;      /* ê */
        case 'c': return 0xE7;      /* ç */
        case 'u': return 0xF9;      /* ù */
        case 'i': return 0xEE;      /* î */
        case 'o': return 0xF4;      /* ô */
        case '\b': return EOS_KEY_ESC;
        default: return EOS_KEY_NONE;
    }
}

static eos_key_t fn_key(uint8_t code)
{
    switch (code) {
        case 183: return EOS_KEY_UP;            /* Fn + K */
        case 184: return EOS_KEY_INSERT;        /* Fn + L */
        case 187: return EOS_KEY_HOME;          /* Fn + X */
        case 188: return EOS_KEY_END;           /* Fn + C */
        case 189: return EOS_KEY_PAGE_UP;       /* Fn + V */
        case 190: return EOS_KEY_PAGE_DOWN;     /* Fn + B */
        case 191: return EOS_KEY_LEFT;          /* Fn + N */
        case 192: return EOS_KEY_DOWN;          /* Fn + M */
        case 193: return EOS_KEY_RIGHT;         /* Fn + $ */
        default: return EOS_KEY_NONE;
    }
}

eos_key_t eos_keymap_translate(uint8_t code, eos_face_t face)
{
    for (size_t i = 0; i < s_change_count; i++) {
        if (s_changes[i].code == code) return s_changes[i].key;
    }
    if (code == '\n') return EOS_KEY_NONE;      /* follows each '\r' */
    if (face == EOS_FACE_CALCULATOR) {
        if (code == 'A') return EOS_KEY_ESC;    /* AC */
        if (code == '`') return '-';            /* +/- */
    }
    if (code == EOS_KEY_BACKSPACE || code == EOS_KEY_TAB || code == EOS_KEY_ENTER || code == EOS_KEY_ESC || code == EOS_KEY_DELETE) return code;
    if (code < 0x20) return EOS_KEY_NONE;
    if (code < 0x7F) return s_azerty && face != EOS_FACE_CALCULATOR ? azerty_letter(code) : code;
    if (code >= ALT_FIRST && code < 180) return alt_key(code);
    return fn_key(code);
}

/* ---- Settings: "keys_layout", and "keys_map" as "71=0061,5a=0100" ---- */

static esp_err_t save_changes(void)
{
    if (s_change_count == 0) {
        eos_config_erase("keys_map");
        return ESP_OK;
    }
    char text[MAX_CHANGES * 8 + 1];
    size_t len = 0;
    for (size_t i = 0; i < s_change_count; i++) {
        len += snprintf(text + len, sizeof(text) - len, "%s%02x=%04x", i ? "," : "", s_changes[i].code, s_changes[i].key);
    }
    return eos_config_set("keys_map", text);
}

void eos_keymap_load(void)
{
    char text[MAX_CHANGES * 8 + 1];
    s_azerty = eos_config_get("keys_layout", text, sizeof(text)) == ESP_OK && strcmp(text, "azerty") == 0;
    s_change_count = 0;
    if (eos_config_get("keys_map", text, sizeof(text)) != ESP_OK) return;
    unsigned code, key;
    for (const char *p = text; p && s_change_count < MAX_CHANGES && sscanf(p, "%2x=%4x", &code, &key) == 2; ) {
        s_changes[s_change_count++] = (change_t){ code, key };
        p = strchr(p, ',');
        if (p) p++;
    }
}

esp_err_t eos_keymap_set_layout(const char *layout)
{
    const bool azerty = strcmp(layout, "azerty") == 0;
    if (!azerty && strcmp(layout, "qwerty") != 0) return ESP_ERR_INVALID_ARG;
    s_azerty = azerty;
    return eos_config_set("keys_layout", layout);
}

const char *eos_keymap_layout(void) { return s_azerty ? "azerty" : "qwerty"; }

esp_err_t eos_keymap_set(uint8_t code, eos_key_t key)
{
    size_t i = 0;
    while (i < s_change_count && s_changes[i].code != code) i++;
    if (key == EOS_KEY_NONE) {
        if (i == s_change_count) return ESP_OK;
        s_changes[i] = s_changes[--s_change_count];
    } else {
        if (i == MAX_CHANGES) return ESP_ERR_NO_MEM;
        s_changes[i] = (change_t){ code, key };
        if (i == s_change_count) s_change_count++;
    }
    return save_changes();
}

esp_err_t eos_keymap_reset(void)
{
    s_change_count = 0;
    return save_changes();
}

bool eos_keymap_get(size_t index, uint8_t *code, eos_key_t *key)
{
    if (index >= s_change_count) return false;
    *code = s_changes[index].code;
    *key = s_changes[index].key;
    return true;
}
