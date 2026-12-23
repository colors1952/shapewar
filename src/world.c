/*
 * world.c - the static rules of the game: unit stats, maps, and what makes an
 * army legal. Everything the battle (sim.c) and the army code (armycode.c)
 * agree on.
 */
#include "world.h"
#include "rng.h"
#include <assert.h>
#include <string.h>

/* ------------------------------------------------------------------------ *
 * Unit stats. A new shape needs: a UnitType in world.h, a row here, a
 * DRAW_BODY entry in draw.c, an ATTACKS entry in anim.c and its MATCHUPS in test.c (a
 * compile error says so if one of those three is missing). Numbers are placeholders to balance (`make
 * test` prints who beats whom); changing them changes fights, so bump CODE_VERSION.
 * ------------------------------------------------------------------------ */
const UnitDef UNIT_DEFS[U_TYPES] = {
    /* name       cost  hp  dmg  cd  speed  range      min      proj  splash  radius  size  flank  goal */
    { "Circle",    1,   60,   8, 15,  13,   FIX * 9/8,  0,        0,   0,       90,    1,    2,     GOAL_NEAREST },  /* infantry */
    { "Triangle",  2,   30,   9, 20,  11,   FIX * 8,    0,       68,   0,       90,    1,    0,     GOAL_NEAREST },  /* archer   */
    { "Square",    3,  220,  18, 20,   6,   FIX * 2,    0,        0,   0,      110,    1,    3,     GOAL_NEAREST },  /* pikeman  */
    { "Dart",      4,  180,  18, 18,  26,   FIX * 9/8,  0,        0,   0,      110,    1,    1,     GOAL_FLANK   },  /* cavalry  */
    { "Catapult",  6,  190,  90, 65,   4,   FIX * 11,   FIX * 6, 60,   FIX * 5/8, 220, 2,    0,     GOAL_NEAREST },  /* siege    */
};

int hits_to_kill(const UnitDef *by, const UnitDef *target) { return (target->hp + by->dmg - 1) / by->dmg; }

const char *MAP_NAMES[NUM_MAPS] = {
    [MAP_MEADOW] = "Meadow", [MAP_RIVER] = "River", [MAP_FORTRESS] = "Fortress", [MAP_PLAINS] = "Plains",
};

/* ------------------------------------------------------------------------ *
 * Map
 * ------------------------------------------------------------------------ */
int tile_blocks_move(uint8_t t) { return t == T_WATER || t == T_BUILDING; }
int tile_blocks_arrow(uint8_t t)   { return t == T_FOREST || t == T_BUILDING; }
int tile_blocks_boulder(uint8_t t) { return t == T_BUILDING; }

static int walkable(const Map *m, int x, int y)
{
    return x >= 0 && y >= 0 && x < MAP_W && y < MAP_H && !tile_blocks_move(m->t[y][x]);
}

static int tile_step_ok(const Map *m, int x, int y, int dx, int dy)
{
    if (!walkable(m, x + dx, y + dy)) return 0;
    return !dx || !dy || (walkable(m, x + dx, y) && walkable(m, x, y + dy));
}

int map_step_ok(const Map *m, Team team, int size, int x, int y, int dx, int dy)
{
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++)
            if (!tile_step_ok(m, x + i * facing(team), y - j, dx, dy)) return 0;
    return 1;
}

/* the steps a body may take from home tile (x,y), as STEP_BITs */
static uint16_t steps_from(const Map *m, Team team, int size, int x, int y)
{
    unsigned bits = 0;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (map_step_ok(m, team, size, x, y, dx, dy)) bits |= 1u << STEP_BIT(dx, dy);
    return (uint16_t)bits;
}

static void fill(Map *m, int x0, int y0, int x1, int y1, uint8_t t)
{
    assert(0 <= x0 && x0 <= x1 && x1 < MAP_W && 0 <= y0 && y0 <= y1 && y1 < MAP_H);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) m->t[y][x] = t;
}
/* fill and mirror horizontally so maps are fair */
static void fillm(Map *m, int x0, int y0, int x1, int y1, uint8_t t)
{
    fill(m, x0, y0, x1, y1, t);
    fill(m, MIRROR_X(x1), y0, MIRROR_X(x0), y1, t);
}

static void map_build(Map *m, int id)
{
    memset(m, 0, sizeof *m);
    switch (id) {
    case MAP_MEADOW: /* open, a few woods, a pond, a small building cluster */
        fillm(m, 6, 3, 9, 6, T_FOREST);
        fillm(m, 4, 17, 8, 20, T_FOREST);
        fillm(m, 13, 8, 15, 15, T_FOREST);
        fillm(m, 9, 10, 10, 12, T_WATER);
        fill (m, 18, 10, 21, 13, T_BUILDING);
        break;
    case MAP_RIVER: /* only two crossings, forests guard the banks */
        fill (m, 19, 0, 20, MAP_H - 1, T_WATER);
        fill (m, 19, 5, 20, 6, T_GRASS);
        fill (m, 19, 17, 20, 18, T_GRASS);
        fillm(m, 15, 1, 17, 4, T_FOREST);
        fillm(m, 15, 19, 17, 22, T_FOREST);
        fillm(m, 12, 9, 14, 14, T_BUILDING);
        fillm(m, 6, 8, 8, 15, T_FOREST);
        break;
    case MAP_FORTRESS: /* a wall down the middle with one gate */
        fill (m, 19, 0, 20, 8, T_BUILDING);
        fill (m, 19, 15, 20, 23, T_BUILDING);
        fillm(m, 12, 9, 14, 14, T_FOREST);
        fillm(m, 5, 2, 8, 5, T_WATER);
        fillm(m, 5, 18, 8, 21, T_WATER);
        fillm(m, 15, 3, 16, 6, T_FOREST);
        fillm(m, 15, 17, 16, 20, T_FOREST);
        break;
    case MAP_PLAINS: /* open grass, nothing else */
        break;
    }
    for (Team team = TEAM_RED; team <= TEAM_BLUE; team++)
        for (int size = 1; size <= MAX_SIZE; size++)
            for (int y = 0; y < MAP_H; y++)
                for (int x = 0; x < MAP_W; x++) m->steps[team][size - 1][y][x] = steps_from(m, team, size, x, y);
}

const Map *map_get(int id)
{
    static Map maps[NUM_MAPS];
    static int built;
    assert(id >= 0 && id < NUM_MAPS);
    if (!built) {
        for (int i = 0; i < NUM_MAPS; i++) map_build(&maps[i], i);
        built = 1;
    }
    return &maps[id];
}

/* ------------------------------------------------------------------------ *
 * Armies
 * ------------------------------------------------------------------------ */
int place_covers(Placement p, int x, int y)
{
    int size = UNIT_DEFS[p.type].size;
    return x >= p.x && x < p.x + size && y <= p.y && y > p.y - size;
}

int32_t place_center_x(Placement p) { return p.x * FIX + UNIT_DEFS[p.type].size * FIX / 2; }
int32_t place_center_y(Placement p) { return (p.y + 1) * FIX - UNIT_DEFS[p.type].size * FIX / 2; }

int army_cost(const Army *a)
{
    int c = 0;
    for (int i = 0; i < a->n; i++) c += UNIT_DEFS[a->p[i].type].cost;
    return c;
}

/* Canonical armies compare placement by placement; any total order works, as
 * long as both PCs use the same one. 0 only for identical armies, which is a
 * mirror match (see lobby_start). */
int army_cmp(const Army *a, const Army *b)
{
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = 0; i < a->n; i++) {
        int c = place_cell(a->p[i]) - place_cell(b->p[i]);
        if (!c) c = a->p[i].type - b->p[i].type;
        if (!c) c = a->p[i].goal - b->p[i].goal;
        if (c) return c;
    }
    return 0;
}

/* Marks the tiles p takes up in taken, unless it can't stand there. */
static const char *take_tiles(const Map *m, Placement p, uint8_t taken[MAP_H][HALF_W])
{
    int size = UNIT_DEFS[p.type].size;
    for (int y = p.y - size + 1; y <= p.y; y++)
        for (int x = p.x; x < p.x + size; x++) {
            if (x >= HALF_W || y < 0 || y >= MAP_H) return "unit outside own half";
            if (tile_blocks_move(m->t[y][x]))       return "unit on water/building";
            if (taken[y][x])                        return "two units on one tile";
            taken[y][x] = 1;
        }
    return NULL;
}

/* The one place that says what a legal army is. Checked against the left
 * half, which is the player's own frame (maps are mirror-symmetric). */
const char *army_validate(const Rules *r, const Army *a)
{
    const Map *m = map_get(r->mapid);
    uint8_t taken[MAP_H][HALF_W] = { { 0 } };
    int used[U_TYPES] = { 0 };
    if (a->n <= 0)         return "army has no units";
    if (a->n > MAX_PLACED) return "too many units";
    for (int i = 0; i < a->n; i++) {
        const Placement *p = &a->p[i];
        if (p->type >= U_TYPES)                 return "unknown unit type";
        if (r->stock && ++used[p->type] > r->stock[p->type]) return "more units than you own";
        const char *err = take_tiles(m, *p, taken);
        if (err)                                return err;
        if (p->goal != GOAL_NEAREST && p->goal != UNIT_DEFS[p->type].goal) return "unit can't follow its order";
        if (i && place_cell(*p) < place_cell(a->p[i - 1])) return "units out of order";
    }
    if (army_cost(a) > r->budget) return "army over budget";
    return NULL;
}

/* a copy of *a with p inserted in canonical order (a->n < MAX_PLACED) */
static Army with_placement(const Army *a, Placement p)
{
    Army t = *a;
    int i = t.n++;
    for (; i > 0 && place_cell(t.p[i - 1]) > place_cell(p); i--) t.p[i] = t.p[i - 1];
    t.p[i] = p;
    return t;
}

int army_add(const Rules *r, Army *a, Placement p)
{
    if (a->n >= MAX_PLACED) return 0;
    Army t = with_placement(a, p);
    if (army_validate(r, &t)) return 0;
    *a = t;
    return 1;
}

int army_at(const Army *a, int x, int y)
{
    for (int i = 0; i < a->n; i++)
        if (place_covers(a->p[i], x, y)) return i;
    return -1;
}

void army_remove_at(Army *a, int x, int y)
{
    int i = army_at(a, x, y);
    if (i < 0) return;
    memmove(&a->p[i], &a->p[i + 1], (size_t)(a->n - i - 1) * sizeof a->p[0]);
    a->n--;
}

int army_refit(const Rules *r, Army *a)
{
    Army keep = { .n = 0 };
    for (int i = 0; i < a->n; i++) army_add(r, &keep, a->p[i]);
    int dropped = a->n - keep.n;
    *a = keep;
    return dropped;
}

Army army_random(const Rules *r, uint32_t *rng)
{
    Army a = { .n = 0 };
    for (int tries = 0; tries < 600; tries++) {
        Placement p;
        p.type = (uint8_t)(rng_next(rng) % U_TYPES);
        p.x    = (uint8_t)(rng_next(rng) % HALF_W);
        p.y    = (uint8_t)(rng_next(rng) % MAP_H);
        p.goal = (uint8_t)(rng_next(rng) >> 16 & 1 ? UNIT_DEFS[p.type].goal : GOAL_NEAREST);
        army_add(r, &a, p);
    }
    return a;
}
