/*
 * world.h - the static rules of the game (world.c): unit stats, maps, and what
 * makes an army legal. Shared by the battle (sim.c), the army code
 * (armycode.c) and the lobby (lobby.c). NO graphics, NO libraries, NO floats.
 *
 * Units: positions and distances are in 1/FIX tile ("sub-units").
 */
#ifndef WORLD_H
#define WORLD_H

#include <stdint.h>

#define MAP_W      40
#define MAP_H      24
#define HALF_W     (MAP_W / 2)
#define MIRROR_X(x) (MAP_W - 1 - (x))   /* tile column seen from the other side */
#define FIX_SHIFT  8
#define FIX        (1 << FIX_SHIFT) /* sub-units per tile */
#define TILE_OF(p)     ((int)((p) >> FIX_SHIFT))   /* sub-unit position -> tile */
#define TILE_CENTER(t) ((t) * FIX + FIX / 2)        /* tile -> sub-unit centre  */
#define MAX_PLACED 31               /* per army; must fit armycode.c's COUNT_BITS */
#define BUDGET     24               /* points each player may spend */
#define NUM_MAPS   3

typedef enum { T_GRASS = 0, T_WATER, T_FOREST, T_BUILDING } Tile;
/* grass: free.  water: blocks movement only.  forest: blocks shots only.
 * building: blocks both. */

typedef enum { U_CIRCLE = 0, U_TRIANGLE, U_SQUARE, U_TYPES } UnitType;
typedef enum { TEAM_RED = 0, TEAM_BLUE = 1 } Team;   /* red = left half, blue = right half */

/* +1 / -1: the x direction a team advances in. Blue is red reflected in x, so
 * every rule (and drawing) that cares about left/right goes through this. */
static inline int facing(Team team) { return team == TEAM_RED ? 1 : -1; }

typedef struct {
    const char *name;
    int cost, hp, dmg;
    int cooldown;     /* ticks between attacks */
    int speed;        /* sub-units per tick */
    int range;        /* sub-units (melee = reach) */
    int proj_speed;   /* 0 = melee, otherwise sub-units per tick */
    int radius;       /* body size, sub-units */
} UnitDef;

extern const UnitDef UNIT_DEFS[U_TYPES];

/* ---- map ---------------------------------------------------------------- *
 * Every map is mirror-symmetric left/right (test.c checks this), so an army
 * means the same thing on either half. Maps are fixed data: map_get hands
 * out the one shared copy, so nobody keeps a map id and a map in sync. */
typedef struct { uint8_t t[MAP_H][MAP_W]; } Map;
extern const char *MAP_NAMES[NUM_MAPS];
const Map *map_get(int id);                 /* 0 <= id < NUM_MAPS */
int  tile_blocks_move(uint8_t t);
int  tile_blocks_shot(uint8_t t);

/* ---- armies (what a player places, and what the army code encodes) ------ *
 * A placement is in the player's OWN frame: x = 0 .. HALF_W-1 counts tiles
 * from the player's back edge, y is the row. On the map that is the left half
 * as-is; sim_init mirrors the blue army onto the right half. Nobody picks a
 * side: army_cmp decides it from the two armies, so both PCs agree.
 *
 * An army is always in canonical order: strictly increasing cell (row, then
 * column). army_validate enforces it, army_add keeps it, so one army has
 * exactly one code and two armies compare without sorting. */
typedef struct { uint8_t type, x, y; } Placement;
typedef struct { Placement p[MAX_PLACED]; int n; } Army;

static inline int place_cell(Placement p) { return p.y * HALF_W + p.x; }

int         army_cost(const Army *a);
const char *army_validate(const Map *m, const Army *a);  /* NULL = ok: THE rules */
int         army_add(const Map *m, Army *a, Placement p); /* 1 if legal and added */
void        army_remove_at(Army *a, int x, int y);
/* < 0: a plays red, > 0: b plays red, 0: identical armies (a mirror match) */
int         army_cmp(const Army *a, const Army *b);
Army        army_random(const Map *m, uint32_t *rng);   /* rng: see rng.h */

#endif
