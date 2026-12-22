/*
 * lobby.h - everything before the fight: the map, your army, the opponent's.
 * Pure game rules, no graphics: any front end (2D now, 3D later) drives it,
 * and test.c exercises it headlessly.
 */
#ifndef LOBBY_H
#define LOBBY_H
#include "sim.h"
#include "armycode.h"

typedef struct {
    Rules rules;    /* the map itself is map_get(rules.mapid) */
    Army  mine;     /* in your own frame: always drawn on the left half */
    Army  opp;      /* opp.n == 0: no opponent loaded */
} Lobby;

void lobby_init(Lobby *l, Rules rules);
/* Switch map: keeps your units that still fit, drops the opponent (their army
 * was for the old map). Returns how many of your units were dropped. */
int  lobby_set_map(Lobby *l, int mapid);
int  lobby_place(Lobby *l, Placement p);        /* 1 if legal and placed */
void lobby_remove_at(Lobby *l, int x, int y);
void lobby_clear(Lobby *l);
/* Your code into out, for your opponent to load: its length, or 0 while you
 * have no units (an empty army has no code). */
int  lobby_code(const Lobby *l, char out[CODE_BUF]);
int  lobby_opp_code(const Lobby *l, char out[CODE_BUF]);   /* same, for the opponent */
/* Load an opponent code. It must be for your map: a code names its map, so
 * switching would change your own code behind your back and the copy your
 * opponent holds would set up a different fight. With no units placed yet
 * there is no code of yours, so you simply move to its map.
 * NULL = loaded, otherwise why not (valid until the next call), and the lobby
 * is unchanged. */
const char *lobby_import(Lobby *l, const char *code);
void lobby_random_opponent(Lobby *l, uint32_t *rng);

/* Which army you are in the fight. In a mirror match both players fielded the
 * identical army, so there is no "you": both PCs show the same neutral result.
 * SEAT_NONE: neither army is "you", as in the sandbox. */
typedef enum { SEAT_RED, SEAT_BLUE, SEAT_MIRROR, SEAT_NONE, SEAT_COUNT } Seat;

/* Set up the fight in *s and say which army is yours in *seat. Red/blue is
 * decided by army_cmp, so both players' PCs set up the identical fight.
 * NULL = started, otherwise why not, and *s, *seat are untouched. */
const char *lobby_start(const Lobby *l, Sim *s, Seat *seat);

/* What the outcome means for the player in `seat`. Two players' PCs give
 * opposite verdicts (WIN / LOSE), or the same one (DRAW, or without a side of
 * your own RED_WINS / BLUE_WINS, since there is no "you"). */
typedef enum {
    VERDICT_RUNNING = 0, VERDICT_WIN, VERDICT_LOSE, VERDICT_DRAW,
    VERDICT_RED_WINS, VERDICT_BLUE_WINS, VERDICT_COUNT
} Verdict;
Verdict lobby_verdict(Seat seat, Outcome o);

#endif
