/*
 * board.h - picking units and putting them on the map, shared by the screens that
 * place armies (place.c, sandbox.c, levels.c). A half is named by the team that starts on it:
 * TEAM_RED = left. Placements are in the army's own frame, as in world.h.
 */
#ifndef BOARD_H
#define BOARD_H
#include "draw.h"
#include "game.h"

int  ctrl_down(void);
Team mouse_half(void);
/* the mouse's tile in the frame of the army on that half; 0 if off the map */
int  mouse_cell(Team half, int *x, int *y);
/* number keys pick the unit to place and its order, from the types r has any of */
void update_picker(Game *g, const Rules *r);
/* What a click on tile (tx,ty), in the army's own frame, places: a big unit that
 * would stick out of its half at the top or front is moved back in. */
Placement selected_at(const Game *g, int tx, int ty);
/* left click adds the selected unit to *a, right click removes the one there */
void click_army(Game *g, const Rules *r, Army *a, Team half);

Rectangle placement_rect(Placement p, Team half);   /* the tiles it takes up, in pixels */
void draw_middle_line(void);
void draw_army(const Army *a, Team half, Color col);
/* what a left click would add to *a, or just a red outline if it can't stand there */
void draw_preview(const Game *g, const Rules *r, const Army *a, Team half, Color col);
/* The units to pick from: what they cost, or if r limits them how many are left. */
void draw_picker(const Game *g, const Rules *r, const Army *a, int y);

#endif
