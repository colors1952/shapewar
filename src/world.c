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
 * Unit stats. A new shape needs: a UnitType in world.h, a row here, a place in
 * FLANK_ORDER, a DRAW_BODY entry in main.c and its MATCHUPS in test.c (a compile
 * error says so if one is missing). Numbers are placeholders to balance (`make
 * test` prints who beats whom); changing them changes fights, so bump CODE_VERSION.
 * ------------------------------------------------------------------------ */
const UnitDef UNIT_DEFS[U_TYPES] = {
    /* name       cost  hp  dmg  cd  speed  range      proj  radius  goal */
    { "Circle",    1,   60,   8, 15,  13,   FIX * 9/8,   0,    90,  GOAL_NEAREST },  /* infantry */
    { "Triangle",  2,   30,   9, 20,  11,   FIX * 8,    68,    90,  GOAL_NEAREST },  /* archer   */
    { "Square",    3,  220,  18, 20,   6,   FIX * 2,     0,   110,  GOAL_NEAREST },  /* pikeman  */
    { "Dart",      4,  180,  18, 18,  26,   FIX * 9/8,   0,   110,  GOAL_FLANK   },  /* cavalry  */
};

const UnitType FLANK_ORDER[] = { U_TRIANGLE, U_DART, U_CIRCLE, U_SQUARE };
_Static_assert(sizeof FLANK_ORDER / sizeof FLANK_ORDER[0] == U_TYPES, "every unit type needs a place in FLANK_ORDER");

const char *MAP_NAMES[NUM_MAPS] = { "Meadow", "River", "Fortress", "Plains" };

/* ------------------------------------------------------------------------ *
 * Map
 * ------------------------------------------------------------------------ */
int tile_blocks_move(uint8_t t) { return t == T_WATER || t == T_BUILDING; }
int tile_blocks_shot(uint8_t t) { return t == T_FOREST || t == T_BUILDING; }

static int walkable(const Map *m, int x, int y)
{
    return x >= 0 && y >= 0 && x < MAP_W && y < MAP_H && !tile_blocks_move(m->t[y][x]);
}

int map_step_ok(const Map *m, int x, int y, int dx, int dy)
{
    if (!walkable(m, x + dx, y + dy)) return 0;
    return !dx || !dy || (walkable(m, x + dx, y) && walkable(m, x, y + dy));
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
    case 0: /* Meadow: open, a few woods, a pond, a small building cluster */
        fillm(m, 6, 3, 9, 6, T_FOREST);
        fillm(m, 4, 17, 8, 20, T_FOREST);
        fillm(m, 13, 8, 15, 15, T_FOREST);
        fillm(m, 9, 10, 10, 12, T_WATER);
        fill (m, 18, 10, 21, 13, T_BUILDING);
        break;
    case 1: /* River: only two crossings, forests guard the banks */
        fill (m, 19, 0, 20, MAP_H - 1, T_WATER);
        fill (m, 19, 5, 20, 6, T_GRASS);
        fill (m, 19, 17, 20, 18, T_GRASS);
        fillm(m, 15, 1, 17, 4, T_FOREST);
        fillm(m, 15, 19, 17, 22, T_FOREST);
        fillm(m, 12, 9, 14, 14, T_BUILDING);
        fillm(m, 6, 8, 8, 15, T_FOREST);
        break;
    case 2: /* Fortress: a wall down the middle with one gate */
        fill (m, 19, 0, 20, 8, T_BUILDING);
        fill (m, 19, 15, 20, 23, T_BUILDING);
        fillm(m, 12, 9, 14, 14, T_FOREST);
        fillm(m, 5, 2, 8, 5, T_WATER);
        fillm(m, 5, 18, 8, 21, T_WATER);
        fillm(m, 15, 3, 16, 6, T_FOREST);
        fillm(m, 15, 17, 16, 20, T_FOREST);
        break;
    case 3: /* Plains: open grass, nothing else */
        break;
    }
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < MAP_W; x++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                    if (map_step_ok(m, x, y, dx, dy)) m->steps[y][x] |= (uint16_t)(1 << STEP_BIT(dx, dy));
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

/* The one place that says what a legal army is. Checked against the left
 * half, which is the player's own frame (maps are mirror-symmetric). */
const char *army_validate(const Rules *r, const Army *a)
{
    const Map *m = map_get(r->mapid);
    if (a->n <= 0)         return "army has no units";
    if (a->n > MAX_PLACED) return "too many units";
    for (int i = 0; i < a->n; i++) {
        const Placement *p = &a->p[i];
        if (p->type >= U_TYPES)                 return "unknown unit type";
        if (p->x >= HALF_W || p->y >= MAP_H)    return "unit outside own half";
        if (tile_blocks_move(m->t[p->y][p->x])) return "unit on water/building";
        if (p->goal != GOAL_NEAREST && p->goal != UNIT_DEFS[p->type].goal) return "unit can't follow its order";
        if (i == 0) continue;
        int prev = place_cell(a->p[i - 1]), cell = place_cell(*p);
        if (cell == prev)                       return "two units on one tile";
        if (cell < prev)                        return "units out of order";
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

void army_remove_at(Army *a, int x, int y)
{
    for (int i = 0; i < a->n; i++)
        if (a->p[i].x == x && a->p[i].y == y) {
            memmove(&a->p[i], &a->p[i + 1], (size_t)(a->n - i - 1) * sizeof a->p[0]);
            a->n--;
            return;
        }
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
