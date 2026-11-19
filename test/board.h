/*
 * test/board.h -- hand-laid boards for the plate's harnesses, as
 * test/cage.h lays one for the old world. Not part of the hamlet
 * binary.
 *
 * Provides: the kinds of node a board wants, found by what the tables
 * say of them and never by name, so that a copy of the tables with
 * every record renamed lays the same boards; and the scenario of
 * request E1-01. Uses only hamlet_plate.h.
 */
#ifndef TEST_BOARD_H
#define TEST_BOARD_H

/* Local Headers */
#include "hamlet_plate.h"

/* Standard Headers */
#include <stddef.h>

/* The first kind of node that is worked and, with bears 0, is spent
 * when it is empty; with bears 1, bears again. NULL for none. */
static inline const hamlet_node_kind *board_kind(int bears)
{
    int i;

    for (i = 0; i < hamlet_tab_node_count(); i++) {
        const hamlet_node_kind *k = hamlet_tab_node(i);

        if (k->piece >= 0 && (k->bears > 0) == (bears != 0))
            return k;
    }
    return NULL;
}

/* The first kind of node that is not worked and shuts its tile to a
 * body: a block to lay in a board's way. NULL for none. */
static inline const hamlet_node_kind *board_block(void)
{
    int i;

    for (i = 0; i < hamlet_tab_node_count(); i++) {
        const hamlet_node_kind *k = hamlet_tab_node(i);

        if (k->piece < 0 &&
            (k->rooted ? hamlet_tab_form(k->form)->room_ml : k->amount) >
                HAMLET_ML_PER_TILE / 2)
            return k;
    }
    return NULL;
}

/* The form of the pieces of such a kind. */
static inline const hamlet_form *board_piece(int bears)
{
    const hamlet_node_kind *k = board_kind(bears);

    return k == NULL ? NULL : hamlet_tab_form(k->piece);
}

/* A flat board w by h on the first edition's tables. 0 or -1. */
static inline int board_new(hamlet_plate *p, uint32_t seed, int w, int h)
{
    return hamlet_plate_board(p, seed, NULL, w, h, NULL);
}

/* The scenario (request E1-01, Scenario): flat ground 8 by 5 with
 * its top at z = 0, founder 1 at (2, 2), a node of the first worked
 * kind at (6, 2) holding two pieces, and the one stockpile tile
 * (0, 2). 0, or -1 with the plate closed. */
static inline int board_scenario(hamlet_plate *p, uint32_t seed)
{
    const hamlet_node_kind *k;

    if (board_new(p, seed, 8, 5) != 0)
        return -1;
    k = board_kind(0);
    if (k == NULL || hamlet_board_stock(p, 0, 2, 1, 1) != 0 ||
        hamlet_board_node(p, 6, 2, k->name, 2 * k->piece_ml) != 0 ||
        hamlet_board_creature(p, 2, 2) != 1) {
        hamlet_plate_close(p);
        return -1;
    }
    return 0;
}

#endif
