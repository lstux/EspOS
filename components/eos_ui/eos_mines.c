#include "eos_mines.h"

#include <stdlib.h>
#include <string.h>

typedef struct { int left, top, right, bottom; } area_t;

/* The square and those around it */
static area_t around(const eos_mines_t *game, int column, int row)
{
    return (area_t){ column > 0 ? column - 1 : 0, row > 0 ? row - 1 : 0,
                     column < game->columns - 1 ? column + 1 : column, row < game->rows - 1 ? row + 1 : row };
}

#define FOR_AROUND(game, column, row, x, y)                                       \
    for (area_t a = around(game, column, row), *once = &a; once; once = NULL)     \
        for (int y = a.top; y <= a.bottom; y++)                                   \
            for (int x = a.left; x <= a.right; x++)

static uint8_t *square(eos_mines_t *game, int column, int row) { return &game->squares[row * game->columns + column]; }

void eos_mines_start(eos_mines_t *game, int columns, int rows, int mines)
{
    memset(game, 0, sizeof(*game));
    game->columns = columns;
    game->rows = rows;
    /* Room for the first square and those around it */
    const int most = columns * rows - 9;
    game->mines = mines < most ? mines : most;
}

static void place_mines(eos_mines_t *game, int column, int row, uint32_t (*random)(void))
{
    for (int left = game->mines; left > 0;) {
        const int x = random() % game->columns, y = random() % game->rows;
        if ((abs(x - column) <= 1 && abs(y - row) <= 1) || (*square(game, x, y) & EOS_MINES_MINE)) continue;
        *square(game, x, y) |= EOS_MINES_MINE;
        FOR_AROUND(game, x, y, i, j) (*square(game, i, j))++;
        left--;
    }
}

static void open_one(eos_mines_t *game, int column, int row)
{
    uint8_t *s = square(game, column, row);
    if (*s & (EOS_MINES_OPEN | EOS_MINES_FLAG)) return;
    *s |= EOS_MINES_OPEN;
    if (*s & EOS_MINES_MINE) {
        *s |= EOS_MINES_HIT;
        game->state = EOS_MINES_LOST;
    }
}

/* Around each open square without a mine near it, until nothing changes. Slower than following them, but without a stack. */
static void spread(eos_mines_t *game)
{
    for (bool changed = true; changed;) {
        changed = false;
        for (int row = 0; row < game->rows; row++) {
            for (int column = 0; column < game->columns; column++) {
                if ((*square(game, column, row) & (EOS_MINES_OPEN | EOS_MINES_MINE | EOS_MINES_AROUND)) != EOS_MINES_OPEN) continue;
                FOR_AROUND(game, column, row, x, y) {
                    if (*square(game, x, y) & (EOS_MINES_OPEN | EOS_MINES_FLAG)) continue;
                    open_one(game, x, y);
                    changed = true;
                }
            }
        }
    }
}

bool eos_mines_dig(eos_mines_t *game, int column, int row, uint32_t (*random)(void))
{
    if (game->state > EOS_MINES_PLAYING) return false;
    const uint8_t s = *square(game, column, row);
    if (s & EOS_MINES_FLAG) return false;
    if (s & EOS_MINES_OPEN) {
        int flags = 0, closed = 0;
        FOR_AROUND(game, column, row, x, y) {
            if (*square(game, x, y) & EOS_MINES_FLAG) flags++;
            else if (!(*square(game, x, y) & EOS_MINES_OPEN)) closed++;
        }
        if (!closed || flags != (s & EOS_MINES_AROUND)) return false;
        FOR_AROUND(game, column, row, x, y) open_one(game, x, y);
    } else {
        if (game->state == EOS_MINES_READY) {
            place_mines(game, column, row, random);
            game->state = EOS_MINES_PLAYING;
        }
        open_one(game, column, row);
    }
    spread(game);
    if (game->state == EOS_MINES_LOST) return true;
    for (int i = 0; i < game->columns * game->rows; i++) {
        if (!(game->squares[i] & (EOS_MINES_OPEN | EOS_MINES_MINE))) return true;
    }
    game->state = EOS_MINES_WON;
    return true;
}

bool eos_mines_flag(eos_mines_t *game, int column, int row)
{
    uint8_t *s = square(game, column, row);
    if (game->state > EOS_MINES_PLAYING || (*s & EOS_MINES_OPEN)) return false;
    *s ^= EOS_MINES_FLAG;
    game->flags += *s & EOS_MINES_FLAG ? 1 : -1;
    return true;
}
