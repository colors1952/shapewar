/*
 * world.h - the static rules of the game (world.c): unit stats, maps, and what
 * makes an army legal. Shared by the battle (sim.c), the army code
 * (armycode.c) and the lobby (lobby.c). NO graphics, NO libraries, NO floats.
 *
 * Units: positions and distances are in 1/FIX tile ("sub-units").
 */
#ifndef WORLD_H
#define WORLD_H

#include <limits.h>
#include <stdint.h>

#define MAP_W      40
#define MAP_H      24
#define HALF_W     (MAP_W / 2)
#define MIRROR_X(x) (MAP_W - 1 - (x))   /* tile column seen from the other side */
#define FIX_SHIFT  8
#define FIX        (1 << FIX_SHIFT) /* sub-units per tile */
#define TILE_OF(p)     ((int)((p) >> FIX_SHIFT))   /* sub-unit position -> tile */
#define TILE_CENTER(t) ((t) * FIX + FIX / 2)        /* tile -> sub-unit centre  */
#define MAX_PLACED 31               /* per army */
#define MULTIPLAYER_BUDGET 24       /* points each player may spend in a multiplayer match; new value: bump CODE_VERSION */
#define NO_BUDGET  INT_MAX          /* armies of any cost */
#define NUM_MAPS   4

typedef enum { T_GRASS = 0, T_WATER, T_FOREST, T_BUILDING } Tile;
/* grass: free.  water: blocks movement only.  forest: blocks shots only.
 * building: blocks both. */

typedef enum { U_CIRCLE = 0, U_TRIANGLE, U_SQUARE, U_DART, U_TYPES } UnitType;
/* The foes a unit marches on. GOAL_NEAREST: whichever is nearest. GOAL_FLANK:
 * the first type in FLANK_ORDER the enemy still has, going around the others. */
typedef enum { GOAL_NEAREST = 0, GOAL_FLANK, GOAL_COUNT } Goal;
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
    Goal goal;        /* its default; a player may order GOAL_NEAREST instead */
} UnitDef;

extern const UnitDef UNIT_DEFS[U_TYPES];
extern const UnitType FLANK_ORDER[U_TYPES];

/* ---- map ---------------------------------------------------------------- *
 * Every map is mirror-symmetric left/right (test.c checks this), so an army
 * means the same thing on either half. Maps are fixed data: map_get hands
 * out the one shared copy, so nobody keeps a map id and a map in sync. */
#define STEP_BIT(dx, dy) (((dy) + 1) * 3 + (dx) + 1)   /* dx, dy in -1..1 */
typedef struct {
    uint8_t  t[MAP_H][MAP_W];
    uint16_t steps[MAP_H][MAP_W];   /* bit STEP_BIT(dx, dy): map_step_ok(x, y, dx, dy) */
} Map;
extern const char *MAP_NAMES[NUM_MAPS];
const Map *map_get(int id);                 /* 0 <= id < NUM_MAPS */
int  tile_blocks_move(uint8_t t);
int  tile_blocks_shot(uint8_t t);
/* Can a unit go from tile (x,y) to (x+dx, y+dy) without clipping a corner? */
int  map_step_ok(const Map *m, int x, int y, int dx, int dy);

/* ---- armies (what a player places, and what the army code encodes) ------ *
 * A placement is in the player's OWN frame: x = 0 .. HALF_W-1 counts tiles
 * from the player's back edge, y is the row. On the map that is the left half
 * as-is; sim_init mirrors the blue army onto the right half. Nobody picks a
 * side: army_cmp decides it from the two armies, so both PCs agree.
 *
 * An army is always in canonical order: strictly increasing cell (row, then
 * column). army_validate enforces it, army_add keeps it, so one army has
 * exactly one code and two armies compare without sorting. */
typedef struct { uint8_t type, x, y, goal; } Placement;
typedef struct { Placement p[MAX_PLACED]; int n; } Army;

static inline int place_cell(Placement p) { return p.y * HALF_W + p.x; }

/* What a legal army must fit: set by the match (multiplayer, a campaign
 * level, the sandbox), not by the army code. */
typedef struct { int mapid, budget; } Rules;

int         army_cost(const Army *a);
const char *army_validate(const Rules *r, const Army *a);  /* NULL = ok: THE rules */
int         army_add(const Rules *r, Army *a, Placement p); /* 1 if legal and added */
void        army_remove_at(Army *a, int x, int y);
/* < 0: a plays red, > 0: b plays red, 0: identical armies (a mirror match) */
int         army_cmp(const Army *a, const Army *b);
Army        army_random(const Rules *r, uint32_t *rng);   /* rng: see rng.h */

#endif
