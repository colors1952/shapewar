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
#define MAX_SIZE   2                /* tiles along a unit's side */
#define MAX_PLACED 31               /* per army */
#define MULTIPLAYER_BUDGET 24       /* points each player may spend in a multiplayer match; new value: bump CODE_VERSION */
#define NO_BUDGET  INT_MAX          /* armies of any cost */

typedef enum { MAP_MEADOW = 0, MAP_RIVER, MAP_FORTRESS, MAP_PLAINS, NUM_MAPS } MapId;
typedef enum { T_GRASS = 0, T_WATER, T_FOREST, T_BUILDING } Tile;
/* grass: free.  water: blocks movement only.  forest: blocks arrows only.
 * building: blocks both. */

typedef enum { U_CIRCLE = 0, U_TRIANGLE, U_SQUARE, U_DART, U_CATAPULT, U_TYPES } UnitType;
/* The foes a unit marches on. GOAL_NEAREST: whichever is nearest. GOAL_FLANK:
 * the nearest of those with the lowest flank_rank the enemy still has, going
 * around the others. */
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
    int min_range;    /* shooters: foes nearer than this can't be shot at */
    int proj_speed;   /* 0 = melee, otherwise sub-units per tick */
    int splash;       /* 0 = shoots arrows, otherwise lobs boulders that hurt every foe this near the landing */
    int radius;       /* body size, sub-units */
    int size;         /* takes up size x size tiles, at most MAX_SIZE */
    int flank_rank;   /* GOAL_FLANK foes hunt the lowest first; equal ranks: whichever is nearer */
    Goal goal;        /* its default; a player may order GOAL_NEAREST instead */
} UnitDef;

extern const UnitDef UNIT_DEFS[U_TYPES];
int hits_to_kill(const UnitDef *by, const UnitDef *target);   /* from full health */

/* ---- map ---------------------------------------------------------------- *
 * Every map is mirror-symmetric left/right (test.c checks this), so an army
 * means the same thing on either half. Maps are fixed data: map_get hands
 * out the one shared copy, so nobody keeps a map id and a map in sync. */
#define STEP_BIT(dx, dy) (((dy) + 1) * 3 + (dx) + 1)   /* dx, dy in -1..1 */
typedef struct {
    uint8_t  t[MAP_H][MAP_W];
    /* [team][unit size - 1], bit STEP_BIT(dx, dy): map_step_ok(..., x, y, dx, dy) */
    uint16_t steps[2][MAX_SIZE][MAP_H][MAP_W];
} Map;
extern const char *MAP_NAMES[NUM_MAPS];
const Map *map_get(int id);                 /* 0 <= id < NUM_MAPS */
int  tile_blocks_move(uint8_t t);
int  tile_blocks_arrow(uint8_t t);
int  tile_blocks_boulder(uint8_t t);   /* lobbed, so it clears the trees */
/* Can a body of size x size tiles go from home tile (x,y) to (x+dx, y+dy)
 * without clipping a corner? Its home tile is the one it is placed by: it covers
 * (x + i * facing(team), y - j) for i, j < size. */
int  map_step_ok(const Map *m, Team team, int size, int x, int y, int dx, int dy);

/* ---- armies (what a player places, and what the army code encodes) ------ *
 * A placement is in the player's OWN frame: x = 0 .. HALF_W-1 counts tiles
 * from the player's back edge, y is the row. On the map that is the left half
 * as-is; sim_init mirrors the blue army onto the right half. Nobody picks a
 * side: army_cmp decides it from the two armies, so both PCs agree.
 *
 * A unit bigger than a tile is placed by its bottom back tile: it also takes up
 * the tiles above and in front of that one.
 *
 * An army is always in canonical order: strictly increasing cell (row, then
 * column). army_validate enforces it, army_add keeps it, so one army has
 * exactly one code and two armies compare without sorting. */
typedef struct { uint8_t type, x, y, goal; } Placement;
typedef struct { Placement p[MAX_PLACED]; int n; } Army;

static inline int place_cell(Placement p) { return p.y * HALF_W + p.x; }
int     place_covers(Placement p, int x, int y);   /* does p take up tile (x,y)? */
int32_t place_center_x(Placement p);               /* sub-units, own frame */
int32_t place_center_y(Placement p);

/* What a legal army must fit: set by the match (multiplayer, a campaign
 * level, the sandbox), not by the army code. */
typedef struct {
    int        mapid, budget;
    const int *stock;   /* [U_TYPES]: how many of each type there are to place; NULL: any number */
} Rules;

int         army_cost(const Army *a);
const char *army_validate(const Rules *r, const Army *a);  /* NULL = ok: THE rules */
int         army_add(const Rules *r, Army *a, Placement p); /* 1 if legal and added */
int         army_at(const Army *a, int x, int y);           /* index of the unit on tile (x,y), or -1 */
void        army_remove_at(Army *a, int x, int y);          /* the unit on tile (x,y), if any */
/* Drops the units that are not legal under r; returns how many. */
int         army_refit(const Rules *r, Army *a);
/* < 0: a plays red, > 0: b plays red, 0: identical armies (a mirror match) */
int         army_cmp(const Army *a, const Army *b);
Army        army_random(const Rules *r, uint32_t *rng);   /* rng: see rng.h */

#endif
