/*
 * board.h - picking units and putting them on the map, shared by the screens that
 * place armies (place.c, sandbox.c). A half is named by the team that starts on it:
 * TEAM_RED = left. Placements are in the army's own frame, as in world.h.
 */
#ifndef BOARD_H
#define BOARD_H
#include "draw.h"
#include "game.h"

int  ctrl_down(void);
int  mouse_tile(int *tx, int *ty);              /* 0 if the mouse is off the map */
void update_picker(Game *g);                    /* number keys pick the unit to place and its order */
/* What a click on tile (tx,ty), in the army's own frame, places: a big unit that
 * would stick out of its half at the top or front is moved back in. */
Placement selected_at(const Game *g, int tx, int ty);

void draw_placement(Placement p, Team half, Color col);
/* p as a click would add it to *a, or just a red outline if it can't stand there */
void draw_preview(const Rules *r, const Army *a, Placement p, Team half, Color col);
void draw_picker(const Game *g, int y);

#endif
