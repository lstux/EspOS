/* Host test of the rules of the minesweeper. */
#include "eos_mines.h"

#include <stdio.h>
#include <stdlib.h>

static int s_failed;
static eos_mines_t s_game;

static void check(const char *what, int got, int expected)
{
    printf("%s  %s\n", got == expected ? "ok  " : "FAIL", what);
    if (got != expected) printf("      %d instead of %d\n", got, expected);
    s_failed += got != expected;
}

static uint32_t next_random(void) { return (uint32_t)rand(); }

/* The mines go where this list says: x, y, x, y... */
static const uint32_t *s_list;
static uint32_t from_list(void) { return *s_list++; }

static int count(int bits)
{
    int n = 0;
    for (int i = 0; i < s_game.columns * s_game.rows; i++) n += (s_game.squares[i] & bits) != 0;
    return n;
}

int main(void)
{
    /*  . . . . *
        . . . . .
        . . . . .
        * . . . *   */
    static const uint32_t places[] = { 4, 0,  0, 0,  0, 3,  4, 3 };        /* the second one is next to the first dig */
    s_list = places;
    eos_mines_start(&s_game, 5, 4, 3);
    check("no mine before the first dig", count(EOS_MINES_MINE), 0);
    check("a flag before the first dig", eos_mines_flag(&s_game, 4, 0) && s_game.flags == 1, 1);
    check("dig", eos_mines_dig(&s_game, 1, 0, from_list), 1);
    check("the mines", count(EOS_MINES_MINE), 3);
    check("none next to the first dig", s_game.squares[0] & EOS_MINES_MINE, 0);
    check("numbers", (s_game.squares[1 * 5 + 3] & EOS_MINES_AROUND) * 10 + (s_game.squares[2 * 5 + 1] & EOS_MINES_AROUND), 11);
    check("two squares are left", count(EOS_MINES_OPEN), 15);
    eos_mines_dig(&s_game, 4, 1, from_list);
    check("not won yet", s_game.state, EOS_MINES_PLAYING);
    eos_mines_dig(&s_game, 4, 2, from_list);
    check("all the squares without a mine opened, so won", s_game.state, EOS_MINES_WON);
    check("nothing to dig after the end", eos_mines_dig(&s_game, 0, 3, from_list), 0);
    check("nor to flag", eos_mines_flag(&s_game, 0, 3), 0);

    /*  . . . * .     a wall of mines: the right side stays closed
        . . . * .
        . . . * .
        . . . * .   */
    static const uint32_t wall[] = { 3, 0, 3, 1, 3, 2, 3, 3 };
    s_list = wall;
    eos_mines_start(&s_game, 5, 4, 4);
    eos_mines_dig(&s_game, 0, 0, from_list);
    check("opened up to the numbers", count(EOS_MINES_OPEN), 12);
    check("still playing", s_game.state, EOS_MINES_PLAYING);
    check("an open square whose mines have no flag", eos_mines_dig(&s_game, 2, 0, from_list), 0);
    eos_mines_flag(&s_game, 3, 0);
    eos_mines_flag(&s_game, 3, 1);
    check("no dig on a flag", eos_mines_dig(&s_game, 3, 0, from_list), 0);
    check("nothing left around", eos_mines_dig(&s_game, 2, 0, from_list), 0);
    eos_mines_dig(&s_game, 4, 0, from_list);
    check("one more", count(EOS_MINES_OPEN), 13);
    check("the others around it", eos_mines_dig(&s_game, 4, 0, from_list) && count(EOS_MINES_OPEN) == 14, 1);
    check("a flag removed", eos_mines_flag(&s_game, 3, 1) && s_game.flags == 1, 1);
    check("a mine", eos_mines_dig(&s_game, 3, 1, from_list) && s_game.state == EOS_MINES_LOST, 1);
    check("which one", (s_game.squares[1 * 5 + 3] & EOS_MINES_HIT) != 0, 1);

    /* Games at random, on the smallest and the largest grid */
    int won = 0, lost = 0, wrong = 0;
    for (int i = 0; i < 2000; i++) {
        const int columns = i % 2 ? 24 : 8, rows = i % 2 ? 25 : 5;
        eos_mines_start(&s_game, columns, rows, i % 4 < 2 ? 5 : columns * rows / 5);
        const int first = rand() % (columns * rows);
        eos_mines_dig(&s_game, first % columns, first / columns, next_random);
        if (s_game.state == EOS_MINES_LOST || (s_game.squares[first] & EOS_MINES_AROUND) || count(EOS_MINES_MINE) != s_game.mines) wrong++;
        while (s_game.state == EOS_MINES_PLAYING) {
            const int at = rand() % (columns * rows);
            /* Mostly flags on the mines and digs elsewhere, with some mistakes */
            if ((s_game.squares[at] & EOS_MINES_MINE) && rand() % 200) {
                if (!(s_game.squares[at] & EOS_MINES_FLAG)) eos_mines_flag(&s_game, at % columns, at / columns);
            } else {
                eos_mines_dig(&s_game, at % columns, at / columns, next_random);
            }
        }
        *(s_game.state == EOS_MINES_WON ? &won : &lost) += 1;
        if (s_game.state == EOS_MINES_WON && count(EOS_MINES_OPEN) != columns * rows - s_game.mines) wrong++;
        if (s_game.flags != count(EOS_MINES_FLAG)) wrong++;
    }
    check("2000 games", wrong, 0);
    check("some won and some lost", won > 0 && lost > 0, 1);
    eos_mines_start(&s_game, 5, 4, 100);
    check("no more mines than room", s_game.mines, 11);
    printf("mines: %s\n", s_failed ? "FAILED" : "ok");
    return s_failed != 0;
}
