/*
 * sim.h - the deterministic battle (sim.c). Static rules live in world.h.
 * NO graphics, NO libraries, NO floats.
 *
 * Everything here uses integers only, so two computers that feed in the same
 * two armies get bit-identical fights. That is what makes the "exchange a short
 * code and watch the same battle" idea work. Keep it that way: the renderer
 * (2D now, 3D later) only ever READS Sim; it never changes it.
 *
 * Every tick is simultaneous: all units decide from the same snapshot, then
 * everything is applied together, so neither side gains from acting first.
 */
#ifndef SIM_H
#define SIM_H

#include "world.h"

#define TICK_HZ    30
#define MAX_UNITS  64
#define MAX_PROJ   128
#define MAX_TICKS  (TICK_HZ * 120)  /* 2 minute fight cap */

_Static_assert(2 * MAX_PLACED <= MAX_UNITS, "two full armies must fit MAX_UNITS");

typedef enum {
    OUTCOME_RUNNING = 0, OUTCOME_RED_WINS, OUTCOME_BLUE_WINS, OUTCOME_DRAW, OUTCOME_COUNT
} Outcome;

typedef struct {
    int32_t x, y;
    int16_t hp, cd;
    uint8_t type, team, alive, goal;
} Unit;

typedef struct {
    int32_t x, y, vx, vy;
    int16_t dmg, life;
    uint8_t team, alive;
    int16_t splash;           /* as in UnitDef: 0 = an arrow, otherwise a boulder that lands when life runs out */
    uint8_t ox, oy, ax, ay;   /* origin tile / aim tile: shots ignore these */
} Proj;

typedef struct {
    const Map *map;                   /* map_get(mapid): shared, never changes */
    UnitDef  stats[2][U_TYPES];       /* [team]: each side fights with its own, set by sim_init */
    Unit     u[MAX_UNITS];
    int      nu;
    Proj     pr[MAX_PROJ];
    int      tick;
    Outcome  outcome;
    int      prey[2];                 /* the flank_rank each team's GOAL_FLANK units march on now */
    /* [team][goal][unit size - 1]: path cost to the nearest foe that goal marches
     * on; only those some unit of the team reads are kept up to date */
    uint16_t flow[2][GOAL_COUNT][MAX_SIZE][MAP_H][MAP_W];
} Sim;

/* Both armies valid (so canonical) and in their own frames; use army_cmp to
 * decide which is red. The stats are copied; UNIT_DEFS holds the normal ones. */
void     sim_init(Sim *s, int mapid, const Army *red, const Army *blue,
                  const UnitDef red_stats[U_TYPES], const UnitDef blue_stats[U_TYPES]);
void     sim_step(Sim *s);
const UnitDef *sim_def(const Sim *s, const Unit *u);   /* the stats u fights with */
uint32_t sim_checksum(const Sim *s);   /* all fight state: compare two machines */
/* The index of the foe u (one of s->u) attacks when its cooldown allows: the
 * nearest within its reach, for a shooter one its shot lands on. A flanking
 * unit passes by foes other than its prey unless they are almost touching it.
 * -1 if none. */
int      sim_foe_in_reach(const Sim *s, const Unit *u);
/* The most shots an army with these stats can have in flight at once, whatever
 * its budget: MAX_PLACED shooters, each with every shot it fires within one
 * shot lifetime.
 * Both teams' together must be <= MAX_PROJ; tune MAX_PROJ if new unit stats
 * push them past. */
int      sim_max_shots(const UnitDef stats[U_TYPES]);

#endif
