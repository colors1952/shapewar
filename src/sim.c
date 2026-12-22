/*
 * sim.c - the deterministic battle. Integer-only; see sim.h.
 * Static rules (normal unit stats, maps, army legality) live in world.c; a
 * fight reads unit stats only through sim_def.
 *
 * One tick:  prey -> flow fields -> cooldowns -> plan every unit (reads only)
 *            -> apply attacks -> apply moves -> projectiles -> separation
 *            -> deaths and outcome.
 * Nothing a unit does this tick is visible to another unit's decisions until
 * the next tick, and no rule looks at a unit's index, so unit order never
 * matters (test.c shuffles it and checks).
 *
 * Mirror symmetry: blue is red reflected by x -> MAP_W*FIX - x. Every rule
 * must give the reflected answer for the reflected state (test.c checks this
 * tick by tick), so x -> column goes through tile_x, "on the map" through
 * on_map, and every tie-break that looks at x through facing().
 */
#include "sim.h"
#include <assert.h>
#include <string.h>

#define INF16      0xFFFF
#define FLOW_EVERY 4               /* recompute the flow fields every N ticks */
#define HIT_SLOP   40              /* projectiles hit within body radius + this */
#define CLOSE_FOE  (FIX * 9/10)    /* a flanking unit fights any foe this near */
#define ANY_REACH  (FIX * 1000)    /* farther than any two units can be */
#define BERTH      3               /* tiles a flanking unit tries to keep from foes it passes */

static const int DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
static const int DY[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

/* ------------------------------------------------------------------------ *
 * Integer vector helpers
 * ------------------------------------------------------------------------ */
static uint32_t isqrt64(uint64_t n)
{
    uint64_t r = 0, bit = 1ULL << 62;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return (uint32_t)r;
}

static int64_t dist2(int64_t dx, int64_t dy) { return dx * dx + dy * dy; }
static int64_t len(int64_t dx, int64_t dy)   { return isqrt64((uint64_t)dist2(dx, dy)); }

/* (dx,dy) rescaled to length k, given its current length d > 0 */
static void scale(int64_t dx, int64_t dy, int64_t d, int64_t k, int32_t *ox, int32_t *oy)
{
    *ox = (int32_t)(dx * k / d);
    *oy = (int32_t)(dy * k / d);
}

/* ------------------------------------------------------------------------ *
 * Terrain queries
 * ------------------------------------------------------------------------ */
/* Is sub-unit point (x,y) on the map? Reflection swaps the two x edges, so
 * both count as off it; y is never reflected. */
static int on_map(int32_t x, int32_t y)
{
    return x > 0 && x < MAP_W * FIX && y >= 0 && y < MAP_H * FIX;
}

/* The column of sub-unit x (on the map). Plain TILE_OF rounds down, so a point
 * exactly on a tile edge would land in the right-hand tile for both teams;
 * rounding toward the centre line keeps the reflection exact. */
static int tile_x(int32_t x)
{
    return x < MAP_W * FIX / 2 ? TILE_OF(x) : MIRROR_X(TILE_OF(MAP_W * FIX - x));
}

typedef struct { int x, y; } Cell;

const UnitDef *sim_def(const Sim *s, const Unit *u) { return &s->stats[u->team][u->type]; }

/* the home tile (see map_step_ok) of u's body if its centre were at (x,y) */
static Cell home_at(const Sim *s, const Unit *u, int32_t x, int32_t y)
{
    int32_t off = (sim_def(s, u)->size - 1) * FIX / 2;
    return (Cell){ tile_x(x - off * facing(u->team)), TILE_OF(y + off) };
}
static Cell home_of(const Sim *s, const Unit *u) { return home_at(s, u, u->x, u->y); }

/* map_step_ok for a step of at most one tile from a home on the map, from the cache */
static int step_ok(const Sim *s, Team team, int size, Cell home, int dx, int dy)
{
    return s->map->steps[team][size - 1][home.y][home.x] >> STEP_BIT(dx, dy) & 1;
}
/* Can u's centre go to sub-unit (x,y)? The flow field's rule, so a move or a
 * push never clips a corner the path itself would avoid. Pushes add up, so
 * this may be more than one tile: no cache. */
static int move_ok(const Sim *s, const Unit *u, int32_t x, int32_t y)
{
    if (!on_map(x, y)) return 0;
    Cell from = home_of(s, u), to = home_at(s, u, x, y);
    return map_step_ok(s->map, u->team, sim_def(s, u)->size, from.x, from.y, to.x - from.x, to.y - from.y);
}

/* A unit that `team` may target. Units killed this tick stay targetable until
 * the tick ends: all damage in a tick lands together. */
static int is_foe(Team team, const Unit *e)
{
    return e->alive && e->team != team;
}

/* Is foe e one of those `goal` marches on? (is_foe says whether it is a foe) */
static int is_quarry(const Sim *s, Goal goal, const Unit *e)
{
    switch (goal) {
    case GOAL_NEAREST: return 1;
    case GOAL_FLANK:   return sim_def(s, e)->flank_rank == s->prey[!e->team];
    case GOAL_COUNT:   break;
    }
    assert(!"unknown goal");
    return 0;
}

/* Order between two units on the same spot, from what they are: never from
 * their index. Units equal here are interchangeable, so whichever one a rule
 * then picks, the resulting state is the same. */
static int cmp_body(const Unit *a, const Unit *b)
{
    if (a->type != b->type) return a->type - b->type;
    if (a->goal != b->goal) return a->goal - b->goal;
    if (a->hp != b->hp)     return a->hp - b->hp;
    return a->cd - b->cd;
}

/* the most ticks a shot flies: an arrow falls then, a boulder lands by then */
static int proj_life(const UnitDef *d) { return (d->range + FIX) / d->proj_speed + 1; }

/* squared distance within which an arrow hits e */
static int64_t hit_r2(const Sim *s, const Unit *e)
{
    int64_t r = sim_def(s, e)->radius + HIT_SLOP;
    return r * r;
}

/* Both teams' together must fit MAX_PROJ: when slots run out, whoever asks
 * first (red, by index) would get them. test.c checks it for the normal stats,
 * whatever the build flags. */
int sim_max_shots(const UnitDef stats[U_TYPES])
{
    int most = 0;                      /* shots one unit can have in flight */
    for (int t = 0; t < U_TYPES; t++) {
        const UnitDef *d = &stats[t];
        if (!d->proj_speed) continue;
        int n = (proj_life(d) + d->cooldown - 1) / d->cooldown;
        if (n > most) most = n;
    }
    return MAX_PLACED * most;
}

/* ------------------------------------------------------------------------ *
 * Init
 * ------------------------------------------------------------------------ */
void sim_init(Sim *s, int mapid, const Army *red, const Army *blue,
              const UnitDef red_stats[U_TYPES], const UnitDef blue_stats[U_TYPES])
{
    assert(sim_max_shots(red_stats) + sim_max_shots(blue_stats) <= MAX_PROJ);
    memset(s, 0, sizeof *s);
    s->map = map_get(mapid);
    memcpy(s->stats[TEAM_RED], red_stats, sizeof s->stats[TEAM_RED]);
    memcpy(s->stats[TEAM_BLUE], blue_stats, sizeof s->stats[TEAM_BLUE]);
    s->outcome = OUTCOME_RUNNING;
    const Army *src[2] = { red, blue };
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < src[t]->n; i++) {
            const Placement *p = &src[t]->p[i];
            Unit *u = &s->u[s->nu++];
            u->type  = p->type;
            u->goal  = p->goal;
            u->team  = (uint8_t)t;
            u->hp    = (int16_t)sim_def(s, u)->hp;
            int32_t x = place_center_x(*p);
            u->x     = t == TEAM_BLUE ? MAP_W * FIX - x : x;                 /* own frame -> map */
            u->y     = place_center_y(*p);
            u->alive = 1;
        }
}

/* ------------------------------------------------------------------------ *
 * Pathing: a multi-source search from every tile holding a foe the goal marches
 * on gives each team a path cost field per goal and body size, by home tile;
 * units just walk downhill.
 * Cheap, handles water/buildings/bridges.
 * ------------------------------------------------------------------------ */
/* What stepping onto each tile costs: 1, plus more the nearer it is to a foe
 * the goal does not march on, so paths curve around those where there is room.
 * GOAL_NEAREST marches on every foe, so there every tile costs 1. */
static void tile_costs(const Sim *s, Team team, Goal goal, uint8_t cost[MAP_H][MAP_W])
{
    memset(cost, 1, MAP_H * MAP_W);
    for (int i = 0; i < s->nu; i++) {
        const Unit *u = &s->u[i];
        if (!is_foe(team, u) || is_quarry(s, goal, u)) continue;
        int tx = tile_x(u->x), ty = TILE_OF(u->y);
        for (int dy = -BERTH; dy <= BERTH; dy++)
            for (int dx = -BERTH; dx <= BERTH; dx++) {
                int x = tx + dx, y = ty + dy, c = 2 + BERTH * BERTH - dx * dx - dy * dy;
                if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) continue;
                if (c > cost[y][x]) cost[y][x] = (uint8_t)c;
            }
    }
}

static void compute_flow(Sim *s, Team team, Goal goal, int size)
{
    uint16_t (*d)[MAP_W] = s->flow[team][goal][size - 1];
    uint8_t cost[MAP_H][MAP_W], queued[MAP_H][MAP_W] = { { 0 } };
    int16_t queue[MAP_W * MAP_H];      /* a ring: each tile is in it at most once */
    int head = 0, n = 0;
    tile_costs(s, team, goal, cost);
    memset(d, 0xFF, sizeof s->flow[team][goal][size - 1]);
    for (int i = 0; i < s->nu; i++) {
        const Unit *u = &s->u[i];
        if (!is_foe(team, u) || !is_quarry(s, goal, u)) continue;
        for (int j = 0; j < size; j++)
            for (int i = 0; i < size; i++) {          /* every home that puts a body over the foe */
                Cell home = { tile_x(u->x) - i * facing(team), TILE_OF(u->y) + j };
                if (!map_step_ok(s->map, team, size, home.x, home.y, 0, 0) || d[home.y][home.x] != INF16) continue;
                d[home.y][home.x] = 0;
                queue[n++] = (int16_t)(home.y * MAP_W + home.x);
            }
    }
    while (n) {
        int x = queue[head] % MAP_W, y = queue[head] / MAP_W;
        head = (head + 1) % (MAP_W * MAP_H); n--;
        queued[y][x] = 0;
        for (int k = 0; k < 8; k++) {
            if (!step_ok(s, team, size, (Cell){ x, y }, DX[k], DY[k])) continue;
            int nx = x + DX[k], ny = y + DY[k], nd = d[y][x] + cost[ny][nx];
            if (d[ny][nx] <= nd) continue;
            d[ny][nx] = (uint16_t)nd;
            if (queued[ny][nx]) continue;     /* a cheaper way to a tile still waiting */
            queued[ny][nx] = 1;
            queue[(head + n++) % (MAP_W * MAP_H)] = (int16_t)(ny * MAP_W + nx);
        }
    }
}

/* Only the fields some unit of `team` can read: any unit may fall back to
 * GOAL_NEAREST, a field of another goal is read only by a unit that has it. */
static void compute_flows(Sim *s, Team team)
{
    int used[GOAL_COUNT][MAX_SIZE] = { { 0 } };
    for (int i = 0; i < s->nu; i++) {
        const Unit *u = &s->u[i];
        if (!u->alive || u->team != team) continue;
        int size = sim_def(s, u)->size;
        used[u->goal][size - 1] = used[GOAL_NEAREST][size - 1] = 1;
    }
    for (Goal g = 0; g < GOAL_COUNT; g++)
        for (int size = 1; size <= MAX_SIZE; size++)
            if (used[g][size - 1]) compute_flow(s, team, g, size);
}

/* Sets s->prey[team] to the lowest flank_rank the enemy still has.
 * Returns whether it changed. */
static int update_prey(Sim *s, Team team)
{
    int lowest = INT_MAX, was = s->prey[team];
    for (int i = 0; i < s->nu; i++) {
        int rank = sim_def(s, &s->u[i])->flank_rank;
        if (is_foe(team, &s->u[i]) && rank < lowest) lowest = rank;
    }
    s->prey[team] = lowest;
    return lowest != was;
}

/* The shot u fires at tg, before its first tick of flight. A boulder is timed to
 * land where tg stands now. */
static Proj shot_at(const Sim *s, const Unit *u, const Unit *tg)
{
    const UnitDef *d = sim_def(s, u);
    int64_t dx = tg->x - u->x, dy = tg->y - u->y, dist = len(dx, dy);
    Proj p = {
        .x = u->x, .y = u->y, .dmg = (int16_t)d->dmg, .life = (int16_t)proj_life(d),
        .splash = (int16_t)d->splash, .team = u->team, .alive = 1,
        .ox = (uint8_t)tile_x(u->x),  .oy = (uint8_t)TILE_OF(u->y),
        .ax = (uint8_t)tile_x(tg->x), .ay = (uint8_t)TILE_OF(tg->y),
    };
    if (d->splash) {
        p.life = (int16_t)(dist / d->proj_speed + 1);
        p.vx = (int32_t)(dx / p.life);
        p.vy = (int32_t)(dy / p.life);
    } else {
        scale(dx, dy, dist ? dist : 1, d->proj_speed, &p.vx, &p.vy);
    }
    return p;
}

/* Does the tile p is over stop it? The shooter's and the target's own tiles
 * never do, so units standing in a forest can shoot out and be hit when the
 * shot reaches them. */
static int terrain_stops(const Sim *s, const Proj *p)
{
    int tx = tile_x(p->x), ty = TILE_OF(p->y);
    if ((tx == p->ox && ty == p->oy) || (tx == p->ax && ty == p->ay)) return 0;
    uint8_t t = s->map->t[ty][tx];
    return p->splash ? tile_blocks_boulder(t) : tile_blocks_arrow(t);
}

typedef enum { SHOT_FLIES, SHOT_SPENT, SHOT_BLOCKED } Flight;   /* spent: its life ran out */

/* one tick of flight */
static Flight shot_fly(const Sim *s, Proj *p)
{
    p->x += p->vx; p->y += p->vy;
    p->life--;
    if (!on_map(p->x, p->y) || terrain_stops(s, p)) return SHOT_BLOCKED;
    return p->life > 0 ? SHOT_FLIES : SHOT_SPENT;
}

/* Would u's shot reach tg if tg stood still? It flies the shot's own path with
 * shot_fly, so an approved shot never ends in terrain. */
static int shot_lands(const Sim *s, const Unit *u, const Unit *tg)
{
    int64_t min = sim_def(s, u)->min_range;
    if (dist2(tg->x - u->x, tg->y - u->y) < min * min) return 0;
    Proj p = shot_at(s, u, tg);
    Flight f;
    while ((f = shot_fly(s, &p)) == SHOT_FLIES)
        if (!p.splash && dist2(tg->x - p.x, tg->y - p.y) <= hit_r2(s, tg)) return 1;
    return p.splash && f == SHOT_SPENT;
}

/* Should `team` pick foe j (distance^2 d2) over its current best (-1 = none)?
 * Nearest wins. Exact ties go to the lower row, then to the foe nearer the
 * chooser's own side of the map, then by cmp_body: never to the lower index. */
static int prefer_foe(const Sim *s, Team team, int j, int64_t d2, int best, int64_t bd)
{
    if (best < 0) return 1;
    if (d2 != bd) return d2 < bd;
    const Unit *a = &s->u[j], *b = &s->u[best];
    if (a->y != b->y) return a->y < b->y;
    if (a->x != b->x) return (a->x - b->x) * facing(team) < 0;
    return cmp_body(a, b) < 0;
}

/* ------------------------------------------------------------------------ *
 * Plan phase: decide what every unit does this tick. Reads only.
 * ------------------------------------------------------------------------ */
typedef struct {
    int     attack;     /* index of the foe to attack now, or -1 */
    int32_t x, y;       /* where the unit will stand after this tick */
} Plan;

/* Closest foe that goal marches on within reach; with need_los, only ones a
 * shot can reach. Reach goes to a foe's centre, but a big body is met as far out
 * as its outer tiles' centres. Returns -1 if none. */
static int find_foe(const Sim *s, const Unit *u, Goal goal, int64_t reach, int need_los)
{
    int best = -1; int64_t bd = 0;
    for (int j = 0; j < s->nu; j++) {
        const Unit *e = &s->u[j];
        if (!is_foe(u->team, e) || !is_quarry(s, goal, e)) continue;
        int64_t d2 = dist2(e->x - u->x, e->y - u->y);
        int64_t r = reach + (sim_def(s, e)->size - 1) * FIX / 2;
        if (d2 > r * r || !prefer_foe(s, u->team, j, d2, best, bd)) continue;
        if (need_los && !shot_lands(s, u, e)) continue;
        best = j; bd = d2;
    }
    return best;
}

/* u's step toward (gx,gy); stays put if blocked */
static void step_toward(const Sim *s, const Unit *u, Plan *p, int32_t gx, int32_t gy)
{
    int speed = sim_def(s, u)->speed;
    int64_t dx = gx - u->x, dy = gy - u->y, d = len(dx, dy);
    int32_t nx = gx, ny = gy;
    if (d > speed) {
        int32_t sx, sy;
        scale(dx, dy, d, speed, &sx, &sy);
        nx = u->x + sx; ny = u->y + sy;
    }
    if (move_ok(s, u, nx, ny)) { p->x = nx; p->y = ny; }
}

/* The goal u marches on now: its own while a path leads to a foe that fits
 * it, else the nearest. */
static Goal goal_of(const Sim *s, const Unit *u)
{
    Cell home = home_of(s, u);
    int reachable = s->flow[u->team][u->goal][sim_def(s, u)->size - 1][home.y][home.x] != INF16;
    return reachable ? (Goal)u->goal : GOAL_NEAREST;
}

int sim_foe_in_reach(const Sim *s, const Unit *u)
{
    const UnitDef *d = sim_def(s, u);
    int64_t reach = d->range;
    int need_los = d->proj_speed > 0;
    if (goal_of(s, u) == GOAL_FLANK) {
        int prey = find_foe(s, u, GOAL_FLANK, reach, need_los);
        if (prey >= 0) return prey;
        reach = CLOSE_FOE;
    }
    return find_foe(s, u, GOAL_NEAREST, reach, need_los);
}

static Plan plan_unit(const Sim *s, const Unit *u)
{
    const UnitDef *d = sim_def(s, u);
    Plan p = { -1, u->x, u->y };

    int target = sim_foe_in_reach(s, u);
    if (target >= 0) {              /* in reach: stand and fight */
        if (u->cd == 0) p.attack = target;
        return p;
    }

    /* a foe too near to shoot at: no use walking even closer */
    if (d->min_range && find_foe(s, u, GOAL_NEAREST, d->min_range, 0) >= 0) return p;

    /* otherwise walk downhill on the flow field of the foes it marches on */
    Cell home = home_of(s, u), to = home;
    Goal goal = goal_of(s, u);
    const uint16_t (*flow)[MAP_W] = s->flow[u->team][goal][d->size - 1];
    uint16_t cur = flow[home.y][home.x];
    if (cur == INF16) return p;     /* enemy unreachable */
    uint16_t best = cur;
    for (int k = 0; k < 8; k++) {   /* ties go to the first in DX order, mirrored for blue */
        int dx = DX[k] * facing(u->team), dy = DY[k];
        if (!step_ok(s, u->team, d->size, home, dx, dy)) continue;
        Cell next = { home.x + dx, home.y + dy };
        uint16_t f = flow[next.y][next.x];
        if (f < best) { best = f; to = next; }
    }
    if (best == 0) {                /* enemy is on this or the next tile: close in */
        int e = find_foe(s, u, goal, ANY_REACH, 0);
        if (e >= 0) step_toward(s, u, &p, s->u[e].x, s->u[e].y);
    } else if (best < cur) {
        int32_t off = (d->size - 1) * FIX / 2;     /* from the home tile's centre to the body's */
        step_toward(s, u, &p, TILE_CENTER(to.x) + off * facing(u->team), TILE_CENTER(to.y) - off);
    }
    return p;
}

/* ------------------------------------------------------------------------ *
 * Apply phase
 * ------------------------------------------------------------------------ */
static void fire(Sim *s, const Unit *u, const Unit *tg)
{
    int i = 0;
    while (s->pr[i].alive) i++;     /* never full: see sim_max_shots */
    s->pr[i] = shot_at(s, u, tg);
}

/* Attacks first, while every unit still stands where the plans saw it. */
static void apply_plans(Sim *s, const Plan *plan)
{
    for (int i = 0; i < s->nu; i++) {
        Unit *u = &s->u[i];
        if (!u->alive || plan[i].attack < 0) continue;
        const UnitDef *d = sim_def(s, u);
        Unit *tg = &s->u[plan[i].attack];
        if (d->proj_speed > 0) fire(s, u, tg);
        else tg->hp -= (int16_t)d->dmg;
        u->cd = (int16_t)d->cooldown;
    }
    for (int i = 0; i < s->nu; i++)
        if (s->u[i].alive) { s->u[i].x = plan[i].x; s->u[i].y = plan[i].y; }
}

/* The foe an arrow hits where it is now, or -1. */
static int arrow_victim(const Sim *s, const Proj *p)
{
    int hit = -1;
    int64_t bd = 0;
    for (int j = 0; j < s->nu; j++) {
        const Unit *e = &s->u[j];
        if (!is_foe(p->team, e)) continue;
        int64_t d2 = dist2(e->x - p->x, e->y - p->y);
        if (d2 <= hit_r2(s, e) && prefer_foe(s, p->team, j, d2, hit, bd)) { hit = j; bd = d2; }
    }
    return hit;
}

/* A boulder lands: every foe whose body is within its splash is hurt. */
static void land_boulder(const Sim *s, const Proj *p, int hurt[MAX_UNITS])
{
    for (int j = 0; j < s->nu; j++) {
        const Unit *e = &s->u[j];
        int64_t r = p->splash + sim_def(s, e)->radius;
        if (is_foe(p->team, e) && dist2(e->x - p->x, e->y - p->y) <= r * r) hurt[j] += p->dmg;
    }
}

/* Every shot picks its victims from the same hp (prefer_foe reads it), then
 * all the damage lands together, so shot slot order never matters. */
static void step_projectiles(Sim *s)
{
    int hurt[MAX_UNITS] = { 0 };
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &s->pr[i];
        if (!p->alive) continue;
        Flight f = shot_fly(s, p);
        if (f != SHOT_FLIES) p->alive = 0;
        if (p->splash) {
            if (f == SHOT_SPENT) land_boulder(s, p, hurt);
        } else if (f == SHOT_FLIES) {
            int hit = arrow_victim(s, p);
            if (hit >= 0) { hurt[hit] += p->dmg; p->alive = 0; }
        }
    }
    for (int i = 0; i < s->nu; i++) s->u[i].hp -= (int16_t)hurt[i];
}

/* Push overlapping bodies apart (never into water/buildings or past their
 * corners). All pushes are measured from the same positions, then applied
 * together. */
static void separate(Sim *s)
{
    int32_t px[MAX_UNITS] = { 0 }, py[MAX_UNITS] = { 0 };
    for (int i = 0; i < s->nu; i++) {
        const Unit *a = &s->u[i];
        if (!a->alive) continue;
        for (int j = i + 1; j < s->nu; j++) {
            const Unit *b = &s->u[j];
            if (!b->alive) continue;
            int64_t min = sim_def(s, a)->radius + sim_def(s, b)->radius;
            int64_t dx = b->x - a->x, dy = b->y - a->y, d2 = dist2(dx, dy);
            if (d2 >= min * min) continue;
            int64_t d = isqrt64((uint64_t)d2);
            /* exactly stacked: foes both step back toward their own sides;
             * teammates are told apart by cmp_body, never by index */
            if (d == 0) {
                int a_back = a->team != b->team || cmp_body(a, b) <= 0;
                dx = a_back ? facing(a->team) : -facing(a->team); dy = 0; d = 1;
            }
            int32_t sx, sy;
            scale(dx, dy, d, (min - d + 1) / 2, &sx, &sy);
            px[i] -= sx; py[i] -= sy;
            px[j] += sx; py[j] += sy;
        }
    }
    for (int i = 0; i < s->nu; i++) {
        Unit *u = &s->u[i];
        if (u->alive && move_ok(s, u, u->x + px[i], u->y + py[i])) { u->x += px[i]; u->y += py[i]; }
    }
}

static Outcome resolve_deaths(Sim *s)
{
    int alive[2] = { 0, 0 }, hp[2] = { 0, 0 };
    for (int i = 0; i < s->nu; i++) {
        Unit *u = &s->u[i];
        if (u->alive && u->hp <= 0) u->alive = 0;
        if (u->alive) { alive[u->team]++; hp[u->team] += u->hp; }
    }
    if (!alive[TEAM_RED] && !alive[TEAM_BLUE]) return OUTCOME_DRAW;
    if (!alive[TEAM_RED])  return OUTCOME_BLUE_WINS;
    if (!alive[TEAM_BLUE]) return OUTCOME_RED_WINS;
    if (s->tick < MAX_TICKS) return OUTCOME_RUNNING;
    return hp[TEAM_RED] > hp[TEAM_BLUE] ? OUTCOME_RED_WINS
         : hp[TEAM_BLUE] > hp[TEAM_RED] ? OUTCOME_BLUE_WINS : OUTCOME_DRAW;
}

void sim_step(Sim *s)
{
    if (s->outcome != OUTCOME_RUNNING) return;
    int new_prey = 0;
    for (Team t = TEAM_RED; t <= TEAM_BLUE; t++) new_prey |= update_prey(s, t);
    if (new_prey || s->tick % FLOW_EVERY == 0)
        for (Team t = TEAM_RED; t <= TEAM_BLUE; t++) compute_flows(s, t);

    for (int i = 0; i < s->nu; i++)
        if (s->u[i].alive && s->u[i].cd > 0) s->u[i].cd--;

    Plan plan[MAX_UNITS];           /* reads only: every unit sees the same state */
    for (int i = 0; i < s->nu; i++)
        if (s->u[i].alive) plan[i] = plan_unit(s, &s->u[i]);
    apply_plans(s, plan);
    step_projectiles(s);
    separate(s);

    s->tick++;
    s->outcome = resolve_deaths(s);
}

static uint32_t fnv_mix(uint32_t h, int32_t v) { return (h ^ (uint32_t)v) * 16777619u; }

/* FNV-1a over all state that changes during a fight, except the cached flow
 * fields (recomputed every FLOW_EVERY ticks) and prey (read off the units);
 * type, team, goal, map and stats are fixed by sim_init. Arrows are summed
 * rather than chained: which slot an arrow sits in depends on firing order, not
 * on the game state, so the slot must not change the checksum. */
uint32_t sim_checksum(const Sim *s)
{
    uint32_t h = 2166136261u, arrows = 0;
    h = fnv_mix(h, s->tick);
    h = fnv_mix(h, s->outcome);
    for (int i = 0; i < s->nu; i++) {
        const Unit *u = &s->u[i];
        const int32_t f[] = { u->x, u->y, u->hp, u->cd, u->alive };
        for (size_t k = 0; k < sizeof f / sizeof f[0]; k++) h = fnv_mix(h, f[k]);
    }
    for (int i = 0; i < MAX_PROJ; i++) {
        const Proj *p = &s->pr[i];
        if (!p->alive) continue;
        const int32_t f[] = { p->x, p->y, p->vx, p->vy, p->dmg, p->life, p->splash, p->team,
                              p->ox, p->oy, p->ax, p->ay };
        uint32_t a = 2166136261u;
        for (size_t k = 0; k < sizeof f / sizeof f[0]; k++) a = fnv_mix(a, f[k]);
        arrows += a;
    }
    return fnv_mix(h, arrows);
}
