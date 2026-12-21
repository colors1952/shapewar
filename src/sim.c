/*
 * sim.c - the deterministic battle. Integer-only; see sim.h.
 * Static rules (unit stats, maps, army legality) live in world.c.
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

/* map_step_ok for a one-tile step from tile (x,y) on the map, from the cache */
static int step_ok(const Sim *s, int x, int y, int dx, int dy)
{
    return s->map->steps[y][x] >> STEP_BIT(dx, dy) & 1;
}
/* Can a unit go from sub-unit (x0,y0) to (x1,y1)? The flow field's rule, so
 * a move or a push never clips a corner the path itself would avoid. Pushes
 * add up, so this may be more than one tile: no cache. */
static int move_ok(const Sim *s, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (!on_map(x1, y1)) return 0;
    int tx = tile_x(x0), ty = TILE_OF(y0);
    return map_step_ok(s->map, tx, ty, tile_x(x1) - tx, TILE_OF(y1) - ty);
}
/* Does tile (tx,ty) stop a shot fired from tile (ax,ay) at tile (bx,by)?
 * The shooter's and the target's own tiles never block, so units standing in
 * a forest can shoot out and be hit when the shot reaches them. */
static int shot_stops_at(const Sim *s, int tx, int ty, int ax, int ay, int bx, int by)
{
    if ((tx == ax && ty == ay) || (tx == bx && ty == by)) return 0;
    return tile_blocks_shot(s->map->t[ty][tx]);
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
    case GOAL_FLANK:   return e->type == s->prey[!e->team];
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

/* ticks an arrow flies before it falls */
static int proj_life(const UnitDef *d) { return (d->range + FIX) / d->proj_speed + 1; }

/* squared distance within which an arrow hits e */
static int64_t hit_r2(const Unit *e)
{
    int64_t r = UNIT_DEFS[e->type].radius + HIT_SLOP;
    return r * r;
}

/* Must fit MAX_PROJ: when slots run out, whoever asks first (red, by index)
 * would get them. test.c checks it, whatever the build flags. */
int sim_max_arrows(void)
{
    int most = 0;                      /* arrows one archer can have in flight */
    for (int t = 0; t < U_TYPES; t++) {
        const UnitDef *d = &UNIT_DEFS[t];
        if (!d->proj_speed) continue;
        int n = (proj_life(d) + d->cooldown - 1) / d->cooldown;
        if (n > most) most = n;
    }
    return 2 * MAX_PLACED * most;
}

/* ------------------------------------------------------------------------ *
 * Init
 * ------------------------------------------------------------------------ */
void sim_init(Sim *s, int mapid, const Army *red, const Army *blue)
{
    assert(sim_max_arrows() <= MAX_PROJ);
    memset(s, 0, sizeof *s);
    s->map = map_get(mapid);
    s->outcome = OUTCOME_RUNNING;
    const Army *src[2] = { red, blue };
    for (int t = 0; t < 2; t++)
        for (int i = 0; i < src[t]->n; i++) {
            const Placement *p = &src[t]->p[i];
            Unit *u = &s->u[s->nu++];
            u->type  = p->type;
            u->goal  = p->goal;
            u->team  = (uint8_t)t;
            u->hp    = (int16_t)UNIT_DEFS[u->type].hp;
            u->x     = TILE_CENTER(t == TEAM_BLUE ? MIRROR_X(p->x) : p->x);  /* own frame -> map */
            u->y     = TILE_CENTER(p->y);
            u->alive = 1;
        }
}

/* ------------------------------------------------------------------------ *
 * Pathing: a multi-source search from every tile holding a foe the goal marches
 * on gives each team a path cost field per goal; units just walk downhill.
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

static void compute_flow(Sim *s, Team team, Goal goal)
{
    uint16_t (*d)[MAP_W] = s->flow[team][goal];
    uint8_t cost[MAP_H][MAP_W], queued[MAP_H][MAP_W] = { { 0 } };
    int16_t queue[MAP_W * MAP_H];      /* a ring: each tile is in it at most once */
    int head = 0, n = 0;
    tile_costs(s, team, goal, cost);
    memset(d, 0xFF, sizeof s->flow[team][goal]);
    for (int i = 0; i < s->nu; i++) {
        const Unit *u = &s->u[i];
        if (!is_foe(team, u) || !is_quarry(s, goal, u)) continue;
        int tx = tile_x(u->x), ty = TILE_OF(u->y);
        if (d[ty][tx] == INF16) { d[ty][tx] = 0; queue[n++] = (int16_t)(ty * MAP_W + tx); }
    }
    while (n) {
        int x = queue[head] % MAP_W, y = queue[head] / MAP_W;
        head = (head + 1) % (MAP_W * MAP_H); n--;
        queued[y][x] = 0;
        for (int k = 0; k < 8; k++) {
            if (!step_ok(s, x, y, DX[k], DY[k])) continue;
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
    int used[GOAL_COUNT] = { [GOAL_NEAREST] = 1 };
    for (int i = 0; i < s->nu; i++)
        if (s->u[i].alive && s->u[i].team == team) used[s->u[i].goal] = 1;
    for (Goal g = 0; g < GOAL_COUNT; g++)
        if (used[g]) compute_flow(s, team, g);
}

/* Sets s->prey[team] to the first type in FLANK_ORDER the enemy still has.
 * Returns whether it changed. */
static int update_prey(Sim *s, Team team)
{
    int has[U_TYPES] = { 0 }, k = 0;
    for (int i = 0; i < s->nu; i++)
        if (is_foe(team, &s->u[i])) has[s->u[i].type] = 1;
    while (k < U_TYPES - 1 && !has[FLANK_ORDER[k]]) k++;
    UnitType was = s->prey[team];
    s->prey[team] = FLANK_ORDER[k];
    return s->prey[team] != was;
}

/* The arrow u fires at tg, before its first tick of flight. */
static Proj arrow_at(const Unit *u, const Unit *tg)
{
    const UnitDef *d = &UNIT_DEFS[u->type];
    int64_t dx = tg->x - u->x, dy = tg->y - u->y, dist = len(dx, dy);
    Proj p = {
        .x = u->x, .y = u->y, .dmg = (int16_t)d->dmg, .life = (int16_t)proj_life(d),
        .team = u->team, .alive = 1,
        .ox = (uint8_t)tile_x(u->x),  .oy = (uint8_t)TILE_OF(u->y),
        .ax = (uint8_t)tile_x(tg->x), .ay = (uint8_t)TILE_OF(tg->y),
    };
    scale(dx, dy, dist ? dist : 1, d->proj_speed, &p.vx, &p.vy);
    return p;
}

/* One tick of flight: 0 once the arrow falls, leaves the map or hits terrain. */
static int arrow_fly(const Sim *s, Proj *p)
{
    p->x += p->vx; p->y += p->vy;
    return --p->life > 0 && on_map(p->x, p->y) &&
           !shot_stops_at(s, tile_x(p->x), TILE_OF(p->y), p->ox, p->oy, p->ax, p->ay);
}

/* Line of sight: would u's arrow reach tg if tg stood still? It flies the
 * arrow's own path with arrow_fly, so an approved shot never ends in terrain. */
static int shot_lands(const Sim *s, const Unit *u, const Unit *tg)
{
    Proj p = arrow_at(u, tg);
    while (arrow_fly(s, &p))
        if (dist2(tg->x - p.x, tg->y - p.y) <= hit_r2(tg)) return 1;
    return 0;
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

/* Closest foe that goal marches on within sqrt(max_r2); with need_los, only
 * ones a shot can reach. Returns -1 if none. */
static int find_foe(const Sim *s, const Unit *u, Goal goal, int64_t max_r2, int need_los)
{
    int best = -1; int64_t bd = 0;
    for (int j = 0; j < s->nu; j++) {
        const Unit *e = &s->u[j];
        if (!is_foe(u->team, e) || !is_quarry(s, goal, e)) continue;
        int64_t d2 = dist2(e->x - u->x, e->y - u->y);
        if (d2 > max_r2 || !prefer_foe(s, u->team, j, d2, best, bd)) continue;
        if (need_los && !shot_lands(s, u, e)) continue;
        best = j; bd = d2;
    }
    return best;
}

/* a step of at most `speed` from (x,y) toward (gx,gy); stays put if blocked */
static void step_toward(const Sim *s, Plan *p, int32_t gx, int32_t gy, int speed)
{
    int64_t dx = gx - p->x, dy = gy - p->y, d = len(dx, dy);
    int32_t nx = gx, ny = gy;
    if (d > speed) {
        int32_t sx, sy;
        scale(dx, dy, d, speed, &sx, &sy);
        nx = p->x + sx; ny = p->y + sy;
    }
    if (move_ok(s, p->x, p->y, nx, ny)) { p->x = nx; p->y = ny; }
}

/* The goal u marches on now: its own while a path leads to a foe that fits
 * it, else the nearest. */
static Goal goal_of(const Sim *s, const Unit *u)
{
    int reachable = s->flow[u->team][u->goal][TILE_OF(u->y)][tile_x(u->x)] != INF16;
    return reachable ? (Goal)u->goal : GOAL_NEAREST;
}

int sim_foe_in_reach(const Sim *s, const Unit *u)
{
    const UnitDef *d = &UNIT_DEFS[u->type];
    int64_t reach = d->range;
    int need_los = d->proj_speed > 0;
    if (goal_of(s, u) == GOAL_FLANK) {
        int prey = find_foe(s, u, GOAL_FLANK, reach * reach, need_los);
        if (prey >= 0) return prey;
        reach = CLOSE_FOE;
    }
    return find_foe(s, u, GOAL_NEAREST, reach * reach, need_los);
}

static Plan plan_unit(const Sim *s, const Unit *u)
{
    const UnitDef *d = &UNIT_DEFS[u->type];
    Plan p = { -1, u->x, u->y };

    int target = sim_foe_in_reach(s, u);
    if (target >= 0) {              /* in reach: stand and fight */
        if (u->cd == 0) p.attack = target;
        return p;
    }

    /* otherwise walk downhill on the flow field of the foes it marches on */
    int tx = tile_x(u->x), ty = TILE_OF(u->y);
    Goal goal = goal_of(s, u);
    const uint16_t (*flow)[MAP_W] = s->flow[u->team][goal];
    uint16_t cur = flow[ty][tx];
    if (cur == INF16) return p;     /* enemy unreachable */
    uint16_t best = cur; int bx = tx, by = ty;
    for (int k = 0; k < 8; k++) {   /* ties go to the first in DX order, mirrored for blue */
        int dx = DX[k] * facing(u->team), dy = DY[k];
        if (!step_ok(s, tx, ty, dx, dy)) continue;
        uint16_t f = flow[ty + dy][tx + dx];
        if (f < best) { best = f; bx = tx + dx; by = ty + dy; }
    }
    if (best == 0) {                /* enemy is on this or the next tile: close in */
        int e = find_foe(s, u, goal, INT64_MAX, 0);
        if (e >= 0) step_toward(s, &p, s->u[e].x, s->u[e].y, d->speed);
    } else if (bx != tx || by != ty) {
        step_toward(s, &p, TILE_CENTER(bx), TILE_CENTER(by), d->speed);
    }
    return p;
}

/* ------------------------------------------------------------------------ *
 * Apply phase
 * ------------------------------------------------------------------------ */
static void fire(Sim *s, const Unit *u, const Unit *tg)
{
    int i = 0;
    while (s->pr[i].alive) i++;     /* never full: sim_max_arrows() <= MAX_PROJ */
    s->pr[i] = arrow_at(u, tg);
}

/* Attacks first, while every unit still stands where the plans saw it. */
static void apply_plans(Sim *s, const Plan *plan)
{
    for (int i = 0; i < s->nu; i++) {
        Unit *u = &s->u[i];
        if (!u->alive || plan[i].attack < 0) continue;
        const UnitDef *d = &UNIT_DEFS[u->type];
        Unit *tg = &s->u[plan[i].attack];
        if (d->proj_speed > 0) fire(s, u, tg);
        else tg->hp -= (int16_t)d->dmg;
        u->cd = (int16_t)d->cooldown;
    }
    for (int i = 0; i < s->nu; i++)
        if (s->u[i].alive) { s->u[i].x = plan[i].x; s->u[i].y = plan[i].y; }
}

/* Every arrow picks its victim from the same hp (prefer_foe reads it), then
 * all the damage lands together, so arrow slot order never matters. */
static void step_projectiles(Sim *s)
{
    int hit[MAX_PROJ];
    for (int i = 0; i < MAX_PROJ; i++) {
        Proj *p = &s->pr[i];
        hit[i] = -1;
        if (!p->alive) continue;
        if (!arrow_fly(s, p)) { p->alive = 0; continue; }
        int64_t bd = 0;
        for (int j = 0; j < s->nu; j++) {
            const Unit *e = &s->u[j];
            if (!is_foe(p->team, e)) continue;
            int64_t d2 = dist2(e->x - p->x, e->y - p->y);
            if (d2 <= hit_r2(e) && prefer_foe(s, p->team, j, d2, hit[i], bd)) { hit[i] = j; bd = d2; }
        }
    }
    for (int i = 0; i < MAX_PROJ; i++)
        if (hit[i] >= 0) { s->u[hit[i]].hp -= s->pr[i].dmg; s->pr[i].alive = 0; }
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
            int64_t min = UNIT_DEFS[a->type].radius + UNIT_DEFS[b->type].radius;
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
        if (u->alive && move_ok(s, u->x, u->y, u->x + px[i], u->y + py[i])) { u->x += px[i]; u->y += py[i]; }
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
 * type, team, goal and map are fixed by sim_init. Arrows are summed rather
 * than chained: which slot an arrow sits in depends on firing order, not on the
 * game state, so the slot must not change the checksum. */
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
        const int32_t f[] = { p->x, p->y, p->vx, p->vy, p->dmg, p->life, p->team,
                              p->ox, p->oy, p->ax, p->ay };
        uint32_t a = 2166136261u;
        for (size_t k = 0; k < sizeof f / sizeof f[0]; k++) a = fnv_mix(a, f[k]);
        arrows += a;
    }
    return fnv_mix(h, arrows);
}
