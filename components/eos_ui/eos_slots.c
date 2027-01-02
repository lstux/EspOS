#include "eos_slots.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* @return true when @a saved has a line for this icon, with its place */
static bool kept(const char *saved, const char *id, int *slot)
{
    const size_t length = strlen(id);
    for (const char *line = saved; *line;) {
        const char *end = strchr(line, '\n');
        const size_t size = end ? (size_t)(end - line) : strlen(line);
        const char *space = memchr(line, ' ', size);
        if (space && size - (space + 1 - line) == length && !memcmp(space + 1, id, length)) {
            *slot = line[0] == '-' ? EOS_SLOT_HIDDEN : atoi(line);
            return *slot < EOS_SLOT_MOST;
        }
        if (!end) break;
        line = end + 1;
    }
    return false;
}

void eos_slots_place(const char *const *ids, int count, const char *saved, int *slots)
{
    bool taken[EOS_SLOT_MOST] = { false };
    const int unplaced = -2;
    for (int i = 0; i < count; i++) {
        int slot;
        slots[i] = unplaced;
        if (!kept(saved, ids[i], &slot)) continue;
        if (slot == EOS_SLOT_HIDDEN) slots[i] = EOS_SLOT_HIDDEN;
        else if (slot >= 0 && !taken[slot]) {
            taken[slot] = true;
            slots[i] = slot;
        }
    }
    int free_slot = 0;
    for (int i = 0; i < count; i++) {
        if (slots[i] != unplaced) continue;
        while (free_slot < EOS_SLOT_MOST - 1 && taken[free_slot]) free_slot++;
        taken[free_slot] = true;
        slots[i] = free_slot;
    }
}

size_t eos_slots_write(char *out, size_t size, const char *const *ids, const int *slots, int count)
{
    size_t at = 0;
    if (size) out[0] = '\0';
    for (int i = 0; i < count; i++) {
        char number[12] = "-";
        if (slots[i] != EOS_SLOT_HIDDEN) snprintf(number, sizeof(number), "%d", slots[i]);
        const int written = snprintf(out + at, size - at, "%s %s\n", number, ids[i]);
        if (written < 0 || (size_t)written >= size - at) {
            out[at] = '\0';
            break;
        }
        at += written;
    }
    return at;
}
