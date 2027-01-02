/*
 * Where each icon of the home screen is: a numbered place, across the pages. Kept as text, one line an icon,
 * "12 id" or "- id" for one that is not shown. No interface, for the tests.
 */
#pragma once
#include <stddef.h>

#define EOS_SLOT_HIDDEN -1
#define EOS_SLOT_MOST 512

/**
 * Gives each of the @a count icons its place: the kept one, or else the first free one, in the order of the list.
 * @param saved what eos_slots_write() made, or "" @param[out] slots a place, or EOS_SLOT_HIDDEN
 */
void eos_slots_place(const char *const *ids, int count, const char *saved, int *slots);
/** @return the length written; lines that don't fit are left out */
size_t eos_slots_write(char *out, size_t size, const char *const *ids, const int *slots, int count);
