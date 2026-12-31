/* The rules of the minesweeper, without the interface, for the tests. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define EOS_MINES_MAX 600           /* squares */

typedef enum { EOS_MINES_READY, EOS_MINES_PLAYING, EOS_MINES_WON, EOS_MINES_LOST } eos_mines_state_t;

enum { EOS_MINES_AROUND = 0x0F, EOS_MINES_MINE = 0x10, EOS_MINES_OPEN = 0x20, EOS_MINES_FLAG = 0x40, EOS_MINES_HIT = 0x80 };

typedef struct {
    int columns, rows, mines;
    int flags;                      /* how many were put */
    eos_mines_state_t state;
    uint8_t squares[EOS_MINES_MAX]; /* line by line: the number of mines around, and the bits above */
} eos_mines_t;

void eos_mines_start(eos_mines_t *game, int columns, int rows, int mines);
/**
 * Opens a square, and those around when there is no mine near it. On an open one whose mines around all have a
 * flag, opens the others around. The first one is never next to a mine: they are only placed then.
 * @param random gives the places of the mines
 * @return false when nothing changed
 */
bool eos_mines_dig(eos_mines_t *game, int column, int row, uint32_t (*random)(void));
/** Puts or removes a flag. @return false when nothing changed */
bool eos_mines_flag(eos_mines_t *game, int column, int row);
