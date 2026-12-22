/* Headless tests: no graphics needed.  `make test` */
#include "test.h"
#include "sim.h"
#include "armycode.h"
#include "lobby.h"
#include "settings.h"
#include "rng.h"
#include <stdio.h>
#include <string.h>

static int fail;
int check(int ok, const char *file, int line, const char *what)
{
    if (!ok) { printf("FAIL %s:%d: %s\n", file, line, what); fail = 1; }
    return ok;
}

static uint32_t rng = 12345;

static Sim run(Sim s)
{
    while (s.outcome == OUTCOME_RUNNING) sim_step(&s);
    return s;
}

static int same_army(Army a, Army b) { return army_cmp(&a, &b) == 0; }

static Rules multiplayer(int map) { return (Rules){ .mapid = map, .budget = MULTIPLAYER_BUDGET }; }
static Rules any_budget(int map)  { return (Rules){ .mapid = map, .budget = NO_BUDGET }; }

Placement unit_at(UnitType type, int x, int y)
{
    return (Placement){ (uint8_t)type, (uint8_t)x, (uint8_t)y, (uint8_t)UNIT_DEFS[type].goal };
}

/* n units of one type spread evenly down the back edge, open on every map */
static Army column(UnitType type, int n)
{
    Army a = { .n = n };
    for (int i = 0; i < n; i++) a.p[i] = unit_at(type, 0, i * MAP_H / n + UNIT_DEFS[type].size - 1);
    return a;
}

/* Armies are written for the left half and mirrored for blue, so every map
 * must be mirror-symmetric or one side would get a different battlefield. */
static void test_maps_symmetric(void)
{
    for (int id = 0; id < NUM_MAPS; id++) {
        const Map *m = map_get(id);
        for (int y = 0; y < MAP_H; y++)
            for (int x = 0; x < HALF_W; x++) CHECK(m->t[y][x] == m->t[y][MIRROR_X(x)]);
    }
}

/* Two players on two PCs swap codes at the same time. Both must run the
 * identical fight and agree on who won. */
static void test_code_swap(int map, int *longest, int wins[OUTCOME_COUNT])
{
    Rules r = multiplayer(map);
    Lobby a, b;
    lobby_init(&a, r); lobby_init(&b, r);
    a.mine = army_random(&r, &rng);
    b.mine = army_random(&r, &rng);
    CHECK(!army_validate(&r, &a.mine) && !army_validate(&r, &b.mine));

    char ha[CODE_BUF], hb[CODE_BUF];
    CHECK(lobby_code(&a, ha) > 0 && lobby_code(&b, hb) > 0);
    if ((int)strlen(ha) > *longest) *longest = (int)strlen(ha);

    CHECK(lobby_import(&a, hb) == NULL && a.rules.mapid == map && same_army(a.opp, b.mine));
    CHECK(lobby_import(&b, ha) == NULL && b.rules.mapid == map && same_army(b.opp, a.mine));
    char back[CODE_BUF];
    CHECK(lobby_opp_code(&a, back) > 0 && !strcmp(back, hb));   /* their code round-trips */

    Sim sa, sb; Seat ta, tb;
    int started_a = CHECK(lobby_start(&a, &sa, &ta) == NULL);
    int started_b = CHECK(lobby_start(&b, &sb, &tb) == NULL);
    if (!started_a || !started_b) return;            /* no fight to run */
    if (same_army(a.mine, b.mine)) CHECK(ta == SEAT_MIRROR && tb == SEAT_MIRROR);
    else CHECK((ta == SEAT_RED && tb == SEAT_BLUE) || (ta == SEAT_BLUE && tb == SEAT_RED));
    sa = run(sa); sb = run(sb);
    CHECK(sim_checksum(&sa) == sim_checksum(&sb));
    CHECK(sa.outcome == sb.outcome);
    wins[sa.outcome]++;

    /* the two screens: one says YOU WIN and the other YOU LOSE, or both agree */
    Verdict va = lobby_verdict(ta, sa.outcome), vb = lobby_verdict(tb, sb.outcome);
    if (va == VERDICT_WIN || va == VERDICT_LOSE)
        CHECK(vb == (va == VERDICT_WIN ? VERDICT_LOSE : VERDICT_WIN));
    else
        CHECK(va == vb && va != VERDICT_RUNNING);

    /* a single-character typo must be rejected, and leave the lobby alone */
    char bad[CODE_BUF]; strcpy(bad, ha); bad[3] = (bad[3] == '7') ? '8' : '7';
    Army before = b.opp;
    CHECK(lobby_import(&b, bad) != NULL && same_army(b.opp, before));
}

/* A code for another map is refused while you have units (switching would
 * change your code under you), leaving the lobby alone. With no units you move
 * to its map. Switching yourself with lobby_set_map then lets it in. */
static void test_import_needs_same_map(void)
{
    for (int i = 0; i < 40; i++) {
        Lobby a, b;
        lobby_init(&a, multiplayer(2)); lobby_init(&b, multiplayer(0));
        a.mine = army_random(&a.rules, &rng);
        b.mine = army_random(&b.rules, &rng);
        lobby_random_opponent(&b, &rng);
        char ha[CODE_BUF];
        CHECK(lobby_code(&a, ha) > 0);

        Lobby before = b;
        CHECK(lobby_import(&b, ha) != NULL);
        CHECK(b.rules.mapid == 0 && same_army(b.mine, before.mine) && same_army(b.opp, before.opp));

        Lobby empty; lobby_init(&empty, multiplayer(0));
        char none[CODE_BUF];
        CHECK(lobby_code(&empty, none) == 0);               /* no units: no code */
        CHECK(lobby_import(&empty, ha) == NULL && empty.rules.mapid == 2 && same_army(empty.opp, a.mine));

        int n = b.mine.n, dropped = lobby_set_map(&b, 2);
        CHECK(b.rules.mapid == 2 && b.opp.n == 0 && dropped == n - b.mine.n);
        CHECK(b.mine.n == 0 || !army_validate(&b.rules, &b.mine));
        CHECK(lobby_import(&b, ha) == NULL && same_army(b.opp, a.mine));
    }
}

/* Both players field the identical army: nobody is "red", both PCs know it,
 * and they still see the same fight. */
static void test_mirror_match(void)
{
    Lobby a, b;
    lobby_init(&a, multiplayer(1)); lobby_init(&b, multiplayer(1));
    a.mine = b.mine = army_random(&a.rules, &rng);
    char h[CODE_BUF];
    CHECK(army_encode(&a.mine, 1, h, sizeof h) > 0);
    CHECK(lobby_import(&a, h) == NULL);
    CHECK(lobby_import(&b, h) == NULL);
    Sim sa, sb; Seat ta, tb;
    int started_a = CHECK(lobby_start(&a, &sa, &ta) == NULL);
    int started_b = CHECK(lobby_start(&b, &sb, &tb) == NULL);
    if (!started_a || !started_b) return;            /* no fight to run */
    CHECK(ta == SEAT_MIRROR && tb == SEAT_MIRROR);
    sa = run(sa); sb = run(sb);
    CHECK(sim_checksum(&sa) == sim_checksum(&sb));
    CHECK(lobby_verdict(ta, sa.outcome) == VERDICT_DRAW && lobby_verdict(tb, sb.outcome) == VERDICT_DRAW);
}

/* Every seat reads every outcome the way the screen should say it. */
static void test_verdicts(void)
{
    static const Verdict want[SEAT_COUNT][OUTCOME_COUNT] = {
        /*               RUNNING          RED_WINS           BLUE_WINS          DRAW */
        [SEAT_RED]    = { VERDICT_RUNNING, VERDICT_WIN,      VERDICT_LOSE,      VERDICT_DRAW },
        [SEAT_BLUE]   = { VERDICT_RUNNING, VERDICT_LOSE,     VERDICT_WIN,       VERDICT_DRAW },
        [SEAT_MIRROR] = { VERDICT_RUNNING, VERDICT_RED_WINS, VERDICT_BLUE_WINS, VERDICT_DRAW },
        [SEAT_NONE]   = { VERDICT_RUNNING, VERDICT_RED_WINS, VERDICT_BLUE_WINS, VERDICT_DRAW },
    };
    for (Seat seat = 0; seat < SEAT_COUNT; seat++)
        for (Outcome o = 0; o < OUTCOME_COUNT; o++)
            CHECK(lobby_verdict(seat, o) == want[seat][o]);
}

/* Is every red unit matched by a blue unit in the reflected state? */
static int mirrored(const Sim *s)
{
    for (int i = 0; i < s->nu; i++) {
        const Unit *r = &s->u[i];
        if (r->team != TEAM_RED) continue;
        int found = 0;
        for (int j = 0; j < s->nu && !found; j++) {
            const Unit *b = &s->u[j];
            found = b->team == TEAM_BLUE && b->type == r->type && b->goal == r->goal && b->x == MAP_W * FIX - r->x &&
                    b->y == r->y && b->hp == r->hp && b->cd == r->cd && b->alive == r->alive;
        }
        if (!found) return 0;
    }
    return 1;
}

/* Neither colour may have an edge: with the same army on both sides, blue
 * must be red's exact reflection on every tick, so the fight is a draw. */
static void test_sides_mirror_exactly(void)
{
    for (int map = 0; map < NUM_MAPS; map++)
        for (int i = 0; i < 60; i++) {
            Rules r = any_budget(map);
            Army a = army_random(&r, &rng);
            Sim s; sim_init(&s, map, &a, &a, UNIT_DEFS, UNIT_DEFS);
            int ok = mirrored(&s);
            while (ok && s.outcome == OUTCOME_RUNNING) { sim_step(&s); ok = mirrored(&s); }
            if (!ok) printf("map %d army %d: symmetry lost at tick %d\n", map, i, s.tick);
            CHECK(ok && s.outcome == OUTCOME_DRAW);
        }
}

/* The lobby refuses to start a fight with an empty side, and says why. */
static void test_start_needs_both_armies(void)
{
    Lobby l; Sim s; Seat seat;
    lobby_init(&l, multiplayer(0));
    CHECK(lobby_start(&l, &s, &seat) != NULL);            /* nothing at all */
    lobby_random_opponent(&l, &rng);
    CHECK(lobby_start(&l, &s, &seat) != NULL);            /* no army of yours */
    l.mine = army_random(&l.rules, &rng);
    CHECK(lobby_start(&l, &s, &seat) == NULL);
}

/* An army that breaks the rules of the map has no code. The budget belongs to
 * the match, not the code: an army over one budget gets in under a bigger one. */
static void test_import_validates(void)
{
    Army pond = { .n = 1, .p = { unit_at(U_CIRCLE, 9, 10) } };   /* the pond on Meadow */
    CHECK(tile_blocks_move(map_get(0)->t[10][9]));
    char h[CODE_BUF]; int mid; Army out;
    CHECK(army_encode(&pond, 0, h, sizeof h) == 0);

    Army squares = { .n = 9 };                               /* 9 * 3 = 27 points */
    for (int i = 0; i < squares.n; i++) squares.p[i] = unit_at(U_SQUARE, 0, i);
    CHECK(army_cost(&squares) > MULTIPLAYER_BUDGET);
    CHECK(army_encode(&squares, 0, h, sizeof h) > 0);
    CHECK(army_import(h, MULTIPLAYER_BUDGET, &mid, &out) != NULL);
    CHECK(army_import(h, NO_BUDGET, &mid, &out) == NULL && same_army(out, squares));
}

/* A line along a column, the usual front line, costs well under a bit a unit:
 * 24 circles down the back edge used to be a 56-character code. */
static void test_column_code_is_short(void)
{
    Army col = column(U_CIRCLE, MAP_H);
    for (int map = 0; map < NUM_MAPS; map++) {
        char h[CODE_BUF];
        CHECK(army_encode(&col, map, h, sizeof h) == 7);
    }
}

/* An army is always in canonical order, so it has exactly one code: placing
 * and removing keep the order, and an army listed out of order has no code
 * even though its units are placed legally. */
static void test_canonical_order(void)
{
    Lobby l; lobby_init(&l, multiplayer(0));
    CHECK(lobby_place(&l, unit_at(U_CIRCLE, 5, 7)));
    CHECK(lobby_place(&l, unit_at(U_SQUARE, 2, 7)));
    CHECK(lobby_place(&l, unit_at(U_TRIANGLE, 9, 1)));
    CHECK(!lobby_place(&l, unit_at(U_CIRCLE, 2, 7)));     /* tile taken */
    CHECK(!army_validate(&l.rules, &l.mine));
    lobby_remove_at(&l, 2, 7);
    CHECK(l.mine.n == 2 && !army_validate(&l.rules, &l.mine));

    Army back = { .n = 2, .p = { l.mine.p[1], l.mine.p[0] } };
    char h[CODE_BUF];
    CHECK(army_encode(&back, 0, h, sizeof h) == 0);
}

/* Is every unit of x matched by an identical unit of y? (nu equal) */
static int same_units(const Sim *x, const Sim *y)
{
    if (x->nu != y->nu) return 0;
    for (int i = 0; i < x->nu; i++) {
        int found = 0;
        for (int j = 0; j < y->nu && !found; j++)
            found = !memcmp(&x->u[i], &y->u[j], sizeof x->u[i]);
        if (!found) return 0;
    }
    return 1;
}

static void reverse_units(Unit *u, int n)
{
    for (int lo = 0, hi = n - 1; lo < hi; lo++, hi--) { Unit t = u[lo]; u[lo] = u[hi]; u[hi] = t; }
}

/* Run s and a copy with each team's units stored in reverse (red holds the
 * first nred) for up to max_ticks: do they stay the same set of units? */
static int order_free(Sim s, int nred, int max_ticks)
{
    Sim r = s;
    reverse_units(r.u, nred);
    reverse_units(r.u + nred, r.nu - nred);
    for (int t = 0; t < max_ticks && s.outcome == OUTCOME_RUNNING; t++) {
        sim_step(&s); sim_step(&r);
        if (!same_units(&s, &r) || s.outcome != r.outcome) return 0;
    }
    return 1;
}

/* No rule may look at a unit's index. Whole fights rarely hit an exact tie,
 * so the tie-breaks also get set-ups built to land on one. */
static void test_unit_order_irrelevant(void)
{
    for (int map = 0; map < NUM_MAPS; map++)
        for (int i = 0; i < 15; i++) {
            Rules r = any_budget(map);
            Army a = army_random(&r, &rng), b = army_random(&r, &rng);
            Sim s; sim_init(&s, map, &a, &b, UNIT_DEFS, UNIT_DEFS);
            CHECK(order_free(s, a.n, MAX_TICKS));
        }

    /* a circle with two foes equally far away in its row (Meadow row 1 is open) */
    Army one = { .n = 1, .p = { unit_at(U_CIRCLE, 10, 1) } };
    Army two = { .n = 2, .p = { unit_at(U_CIRCLE, 0, 1), unit_at(U_SQUARE, 1, 1) } };
    Sim s; sim_init(&s, 0, &one, &two, UNIT_DEFS, UNIT_DEFS);
    s.u[1].x = s.u[0].x - 200; s.u[2].x = s.u[0].x + 200;
    CHECK(order_free(s, 1, 1));

    /* two teammates on the very same spot (same type: they move alike) */
    Army pair = { .n = 2, .p = { unit_at(U_CIRCLE, 0, 1), unit_at(U_CIRCLE, 1, 1) } };
    sim_init(&s, 0, &one, &pair, UNIT_DEFS, UNIT_DEFS);
    s.u[1].x = s.u[2].x = s.u[0].x + 2 * FIX;
    s.u[2].hp = 30;
    CHECK(order_free(s, 1, 1));

    /* two stacked foes with different hp, two arrows landing on them this tick:
     * both pick from the same hp, so both hit the weaker one */
    sim_init(&s, 0, &one, &pair, UNIT_DEFS, UNIT_DEFS);
    s.u[2].x = s.u[1].x; s.u[2].hp = 50;
    Proj arrow = { .x = s.u[1].x, .y = s.u[1].y, .vx = 1, .dmg = 9, .life = 10, .alive = 1 };
    s.pr[0] = s.pr[1] = arrow;
    CHECK(order_free(s, 1, 1));
    Sim t = s; sim_step(&t);
    CHECK(!t.pr[0].alive && !t.pr[1].alive && t.u[1].hp == 60 && t.u[2].hp == 50 - 2 * 9);
}

/* A sword and a pike walk at each other down an open row of Meadow: the
 * pike's reach lands the first hit. */
static void test_pike_outreaches_sword(void)
{
    Army sword = { .n = 1, .p = { unit_at(U_CIRCLE, 10, 1) } };
    Army pike  = { .n = 1, .p = { unit_at(U_SQUARE, 10, 1) } };
    Sim s; sim_init(&s, 0, &sword, &pike, UNIT_DEFS, UNIT_DEFS);
    const int full_sword = s.u[0].hp, full_pike = s.u[1].hp;
    while (s.outcome == OUTCOME_RUNNING && s.u[0].hp == full_sword && s.u[1].hp == full_pike) sim_step(&s);
    CHECK(s.u[0].hp < full_sword && s.u[1].hp == full_pike);
}

/* Meadow, row 1 is open. */
static int hits_to_kill_circle(const UnitDef red_stats[U_TYPES])
{
    Army sword = { .n = 1, .p = { unit_at(U_CIRCLE, 10, 1) } };
    Sim s; sim_init(&s, 0, &sword, &sword, red_stats, UNIT_DEFS);
    int hits = 0;
    while (s.outcome == OUTCOME_RUNNING) {
        const int hp = s.u[1].hp;
        sim_step(&s);
        hits += s.u[1].hp < hp;
    }
    CHECK(!s.u[1].alive);
    return hits;
}

/* Only the side given better stats fights with them. */
static void test_stats_per_team(void)
{
    UnitDef sharp[U_TYPES];
    memcpy(sharp, UNIT_DEFS, sizeof sharp);
    sharp[U_CIRCLE].dmg++;
    CHECK(hits_to_kill_circle(UNIT_DEFS) == 8);
    CHECK(hits_to_kill_circle(sharp) == 7);

    Army sword = { .n = 1, .p = { unit_at(U_CIRCLE, 10, 1) } };
    Sim s; sim_init(&s, 0, &sword, &sword, sharp, UNIT_DEFS);
    CHECK(run(s).outcome == OUTCOME_RED_WINS);
    sim_init(&s, 0, &sword, &sword, UNIT_DEFS, sharp);
    CHECK(run(s).outcome == OUTCOME_BLUE_WINS);
}

/* Cavalry rides past the sword that starts nearer for the archer; with no
 * archer left it turns on the sword. Meadow, rows 1 and 20 are open. */
static void test_cavalry_hunts_archers(void)
{
    Army rider = { .n = 1, .p = { unit_at(U_DART, 10, 1) } };
    Army foes  = { .n = 2, .p = { unit_at(U_CIRCLE, 10, 1), unit_at(U_TRIANGLE, 10, 20) } };
    Sim s; sim_init(&s, 0, &rider, &foes, UNIT_DEFS, UNIT_DEFS);
    const int full_sword = s.u[1].hp;
    while (s.outcome == OUTCOME_RUNNING && s.u[2].alive) sim_step(&s);
    CHECK(s.u[0].alive && s.u[1].hp == full_sword);
    s = run(s);
    CHECK(s.outcome == OUTCOME_RED_WINS);
}

/* An archer no path leads to (walled inside Meadow's building, map tile 20,11)
 * does not freeze the cavalry: it marches on the nearest foe instead. */
static void test_cavalry_skips_unreachable_archers(void)
{
    Army rider = { .n = 1, .p = { unit_at(U_DART, 10, 1) } };
    Army foes  = { .n = 2, .p = { unit_at(U_CIRCLE, 10, 1), unit_at(U_TRIANGLE, 19, 11) } };
    Sim s; sim_init(&s, 0, &rider, &foes, UNIT_DEFS, UNIT_DEFS);
    CHECK(TILE_OF(s.u[2].x) == 20 && TILE_OF(s.u[2].y) == 11);
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) CHECK(tile_blocks_move(s.map->t[11 + dy][20 + dx]));
    const int32_t start = s.u[0].x;
    for (int t = 0; t < 10; t++) sim_step(&s);
    CHECK(s.u[0].x > start);
}

/* Flanking units hunt archers and catapults first, then the other types in turn,
 * moving on as each dies out. */
static void test_flank_order(void)
{
    static const UnitType HUNTED[] = { U_TRIANGLE, U_CATAPULT, U_DART, U_CIRCLE, U_SQUARE };
    Army rider = { .n = 1, .p = { unit_at(U_DART, 0, 0) } };
    Army foes = { .n = U_TYPES };
    for (int t = 0; t < U_TYPES; t++) foes.p[t] = unit_at(t, 0, 2 + 5 * t);
    Sim s; sim_init(&s, MAP_PLAINS, &rider, &foes, UNIT_DEFS, UNIT_DEFS);
    for (int k = 0; k < U_TYPES; k++) {
        sim_step(&s);
        CHECK(s.prey[TEAM_RED] == UNIT_DEFS[HUNTED[k]].flank_rank);
        for (int i = 1; i < s.nu; i++)
            if (s.u[i].type == HUNTED[k]) s.u[i].alive = 0;
    }
}

/* Between an archer and a catapult, a flanking dart attacks whichever is nearer. */
static void test_flanker_picks_nearer_prey(void)
{
    static const UnitType PREY[] = { U_TRIANGLE, U_CATAPULT };
    for (int near = 0; near < 2; near++) {
        Army rider = { .n = 1, .p = { unit_at(U_DART, 10, 12) } };
        Army foes = { .n = 2, .p = { unit_at(PREY[near], 12, 5), unit_at(PREY[!near], 2, 19) } };
        Sim s; sim_init(&s, MAP_PLAINS, &rider, &foes, UNIT_DEFS, UNIT_DEFS);
        const int full_near = s.u[1].hp, full_far = s.u[2].hp;
        while (s.outcome == OUTCOME_RUNNING && s.u[1].hp == full_near && s.u[2].hp == full_far) sim_step(&s);
        CHECK(s.u[1].hp < full_near && s.u[2].hp == full_far);
    }
}

/* A pike stands between a dart and an archer in one row. Ordered to flank, the
 * dart curves around the pike to the archer; ordered to charge, it meets the
 * pike first. */
static void test_dart_orders(void)
{
    for (Goal goal = 0; goal < GOAL_COUNT; goal++) {
        Army rider = { .n = 1, .p = { unit_at(U_DART, 10, 12) } };
        rider.p[0].goal = (uint8_t)goal;
        Army foes = { .n = 2, .p = { unit_at(U_TRIANGLE, 6, 12), unit_at(U_SQUARE, 14, 12) } };
        Sim s; sim_init(&s, MAP_PLAINS, &rider, &foes, UNIT_DEFS, UNIT_DEFS);
        const Unit *dart = &s.u[0], *archer = &s.u[1], *pike = &s.u[2];
        const int32_t row = dart->y;
        const int full_archer = archer->hp, full_pike = pike->hp;
        int strayed = 0;
        while (s.outcome == OUTCOME_RUNNING && archer->hp == full_archer && pike->hp == full_pike) {
            sim_step(&s);
            if (dart->y < row - FIX || dart->y > row + FIX) strayed = 1;
        }
        int flanks = goal == GOAL_FLANK;
        CHECK((archer->hp < full_archer) == flanks && (pike->hp < full_pike) == !flanks && strayed == flanks);
    }
}

/* A flanking dart ignores a sword within its reach, unless it almost touches. */
static void test_flanker_fights_close_foes(void)
{
    Army rider = { .n = 1, .p = { unit_at(U_DART, 10, 12) } };
    Army foes = { .n = 2, .p = { unit_at(U_TRIANGLE, 0, 1), unit_at(U_CIRCLE, 9, 12) } };
    Sim s; sim_init(&s, MAP_PLAINS, &rider, &foes, UNIT_DEFS, UNIT_DEFS);
    sim_step(&s);
    s.u[2].y = s.u[0].y;
    s.u[2].x = s.u[0].x + FIX;
    CHECK(sim_foe_in_reach(&s, &s.u[0]) == -1);
    s.u[2].x = s.u[0].x + FIX * 9/10;
    CHECK(sim_foe_in_reach(&s, &s.u[0]) == 2);
    s.u[0].goal = GOAL_NEAREST;
    s.u[2].x = s.u[0].x + FIX;
    CHECK(sim_foe_in_reach(&s, &s.u[0]) == 2);
}

/* A dart's order is part of the army, so its code carries it; a unit whose
 * type has no such order can't be given one. */
static void test_code_carries_orders(void)
{
    Army flank = { .n = 1, .p = { unit_at(U_DART, 5, 5) } }, charge = flank;
    charge.p[0].goal = GOAL_NEAREST;
    CHECK(!same_army(flank, charge));
    const Army *armies[] = { &flank, &charge };
    for (int i = 0; i < 2; i++) {
        char h[CODE_BUF]; int mid; Army out;
        CHECK(army_encode(armies[i], MAP_PLAINS, h, sizeof h) > 0);
        CHECK(!army_import(h, NO_BUDGET, &mid, &out) && same_army(out, *armies[i]));
    }
    Army sword = { .n = 1, .p = { unit_at(U_CIRCLE, 5, 5) } };
    sword.p[0].goal = GOAL_FLANK;
    CHECK(army_validate(&(Rules){ .mapid = MAP_PLAINS, .budget = NO_BUDGET }, &sword) != NULL);
}

/* The balance the units are meant to have: who beats whom when both sides
 * spend a full multiplayer budget on one type. */
static const struct { UnitType winner, loser; } MATCHUPS[] = {
    { U_SQUARE,   U_CIRCLE   },
    { U_CIRCLE,   U_TRIANGLE },
    { U_TRIANGLE, U_SQUARE   },
    { U_DART,     U_TRIANGLE },
    { U_SQUARE,   U_DART     },
    { U_CIRCLE,   U_DART     },
    { U_CIRCLE,   U_CATAPULT },
    { U_DART,     U_CATAPULT },
    { U_CATAPULT, U_TRIANGLE },
    { U_CATAPULT, U_SQUARE   },
};
#define NUM_MATCHUPS ((int)(sizeof MATCHUPS / sizeof MATCHUPS[0]))
_Static_assert(NUM_MATCHUPS == U_TYPES * (U_TYPES - 1) / 2, "every pair of units needs a matchup");

/* Prints the balance table (the units each side has left, intended winner
 * first) and checks that the intended winner wins on every map. */
static void test_matchups(void)
{
    printf("%-26s", "units left, winner-loser");
    for (int map = 0; map < NUM_MAPS; map++) printf("%10s", MAP_NAMES[map]);
    putchar('\n');
    for (int i = 0; i < NUM_MATCHUPS; i++) {
        const UnitDef *w = &UNIT_DEFS[MATCHUPS[i].winner], *l = &UNIT_DEFS[MATCHUPS[i].loser];
        Army red  = column(MATCHUPS[i].winner, MULTIPLAYER_BUDGET / w->cost);
        Army blue = column(MATCHUPS[i].loser,  MULTIPLAYER_BUDGET / l->cost);
        printf("%2d %-8s > %2d %-8s ", red.n, w->name, blue.n, l->name);
        int upsets = 0;
        for (int map = 0; map < NUM_MAPS; map++) {
            Sim s; sim_init(&s, map, &red, &blue, UNIT_DEFS, UNIT_DEFS);
            s = run(s);
            int left[2] = { 0 };
            for (int k = 0; k < s.nu; k++) left[s.u[k].team] += s.u[k].alive;
            printf("%7d-%-2d", left[TEAM_RED], left[TEAM_BLUE]);
            upsets += s.outcome != OUTCOME_RED_WINS;
        }
        putchar('\n');
        CHECK(upsets == 0);
    }
}

/* Did tile (x0,y0) -> (x1,y1) go diagonally past a tile units can't walk on? */
static int cuts_corner(const Map *m, int x0, int y0, int x1, int y1)
{
    return x0 != x1 && y0 != y1 &&
           (tile_blocks_move(m->t[y0][x1]) || tile_blocks_move(m->t[y1][x0]));
}

/* Moving and being pushed apart obey the same corner rule as the flow field.
 * Two squares overlap by the top-left corner of Meadow's building (tile 18,10),
 * so the push sends the upper one diagonally up-right, past that corner. */
static void test_no_corner_cutting(void)
{
    Army red = { .n = 2, .p = { unit_at(U_SQUARE, 0, 1), unit_at(U_SQUARE, 1, 1) } };
    Army blue = { .n = 1, .p = { unit_at(U_CIRCLE, 0, 1) } };
    Sim s; sim_init(&s, 0, &red, &blue, UNIT_DEFS, UNIT_DEFS);
    CHECK(tile_blocks_move(s.map->t[10][18]));
    s.u[0].x = 18 * FIX - 20; s.u[0].y = 10 * FIX + 20;
    s.u[1].x = s.u[0].x - 30; s.u[1].y = s.u[0].y + 30;
    Sim t = s; sim_step(&t);
    for (int i = 0; i < 2; i++)
        CHECK(!cuts_corner(s.map, TILE_OF(s.u[i].x), TILE_OF(s.u[i].y),
                           TILE_OF(t.u[i].x), TILE_OF(t.u[i].y)));
}

/* The checksum sees cooldowns and arrows in flight, but not which slot an
 * arrow happens to sit in. */
static void test_checksum_covers_state(void)
{
    Army a = { .n = 1, .p = { unit_at(U_TRIANGLE, 2, 1) } };
    Sim s; sim_init(&s, 0, &a, &a, UNIT_DEFS, UNIT_DEFS);
    uint32_t base = sim_checksum(&s);

    Sim t = s; t.u[0].cd = 5;
    CHECK(sim_checksum(&t) != base);

    Proj arrow = { .x = 5 * FIX, .y = FIX, .vx = 68, .dmg = 9, .life = 10, .alive = 1 };
    t = s; t.pr[0] = arrow;
    uint32_t one = sim_checksum(&t);
    CHECK(one != base);
    t.pr[0].alive = 0; t.pr[7] = arrow;
    CHECK(sim_checksum(&t) == one);
    t.pr[7].life--;
    CHECK(sim_checksum(&t) != one);
}

/* A code from another build must be refused by name, not misread. These are
 * a legal two-unit army on each map, from before the version field existed,
 * from version 1, from version 2 (plus its full column of 24 circles), from
 * version 3, from version 4, from version 5 and from version 6. */
static void test_old_code_refused(void)
{
    static const char *OLD[] = { "040MGBGH", "240MGBGK", "440MGBGN",
                                 "810542MC", "8H0542MW", "910542MD",
                                 "G10542MM", "GH0542M4", "H10542MN",
                                 "GC0002G2G1W180S0F08R502T1J0VGF0844C2B180N8B85Y341MGVGECE",
                                 "R0202550C", "R2202550J", "R4202550R",
                                 "S02003D3E80", "S22003D3E86", "S42003D3E8C", "S62003D3E8J",
                                 "T020022TTM", "T220022TTT", "T420022TT0", "T620022TT6",
                                 "V014P3QE", "V814P32N", "VG14P2QK", "VR14P43X" };
    for (size_t i = 0; i < sizeof OLD / sizeof OLD[0]; i++) {
        int mid; Army a;
        const char *err = army_import(OLD[i], NO_BUDGET, &mid, &a);
        CHECK(err && strstr(err, "older version"));
    }
}

/* fire() relies on this; the assert in sim_init vanishes under -DNDEBUG, this does not. */
static void test_arrows_fit(void)
{
    CHECK(2 * sim_max_shots(UNIT_DEFS) <= MAX_PROJ);
}

/* An archer only shoots when its arrow would reach a target that stands still,
 * so that arrow must never end in terrain. The target stands on water, where
 * no path leads, so it never moves; the archer tries every tile within its range. */
static void test_approved_shots_land(void)
{
    Army archer = { .n = 1, .p = { unit_at(U_TRIANGLE, 0, 0) } };
    Army target = { .n = 1, .p = { unit_at(U_CIRCLE, 0, 0) } };
    const UnitDef *d = &UNIT_DEFS[U_TRIANGLE];
    int shots = 0;
    for (int map = 0; map < NUM_MAPS; map++) {
        const Map *m = map_get(map);
        for (int ty = 0; ty < MAP_H; ty++) for (int tx = 0; tx < MAP_W; tx++) {
            if (m->t[ty][tx] != T_WATER) continue;
            for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
                int dx = (x - tx) * FIX, dy = (y - ty) * FIX;
                if (tile_blocks_move(m->t[y][x]) || dx * dx + dy * dy > d->range * d->range) continue;
                Sim s; sim_init(&s, map, &archer, &target, UNIT_DEFS, UNIT_DEFS);
                s.u[0].x = TILE_CENTER(x);  s.u[0].y = TILE_CENTER(y);
                s.u[1].x = TILE_CENTER(tx); s.u[1].y = TILE_CENTER(ty);
                sim_step(&s);
                if (s.u[0].cd != d->cooldown) continue;          /* no shot: no line of sight */
                shots++;
                for (int t = 0; t < 100 && s.pr[0].alive; t++) { s.u[0].cd = 1000; sim_step(&s); }
                if (!CHECK(s.u[1].hp == UNIT_DEFS[U_CIRCLE].hp - d->dmg))
                    printf("map %d: shot from tile %d,%d at %d,%d missed\n", map, x, y, tx, ty);
            }
        }
    }
    CHECK(shots > 0);
}

/* A catapult takes up the tile it is placed by, the one above, and the two in
 * front of those: all must be free, on land and on your half. Clicking any of
 * them removes it. */
static void test_catapult_takes_four_tiles(void)
{
    Rules r = any_budget(0);
    Army a = { .n = 0 };
    CHECK(!army_add(&r, &a, unit_at(U_CATAPULT, 3, 0)));             /* sticks out at the top */
    CHECK(!army_add(&r, &a, unit_at(U_CATAPULT, HALF_W - 1, 1)));    /* and at the front */
    CHECK(tile_blocks_move(map_get(0)->t[10][9]));
    CHECK(!army_add(&r, &a, unit_at(U_CATAPULT, 8, 11)));            /* front half in the pond */
    CHECK(army_add(&r, &a, unit_at(U_CATAPULT, 2, 2)));
    for (int y = 1; y <= 2; y++)
        for (int x = 2; x <= 3; x++) {
            CHECK(!army_add(&r, &a, unit_at(U_CIRCLE, x, y)));
            Army t = a;
            army_remove_at(&t, x, y);
            CHECK(t.n == 0);
        }
    CHECK(!army_add(&r, &a, unit_at(U_CATAPULT, 1, 3)));             /* overlaps by one tile */
    CHECK(army_add(&r, &a, unit_at(U_CATAPULT, 4, 2)));
    CHECK(army_add(&r, &a, unit_at(U_CIRCLE, 2, 3)));

    Army stacked = { .n = 2, .p = { unit_at(U_CIRCLE, 3, 1), unit_at(U_CATAPULT, 2, 2) } };
    char h[CODE_BUF];
    CHECK(army_encode(&stacked, 0, h, sizeof h) == 0);               /* so its code is refused too */
}

/* Meadow's wood stops arrows, boulders fly over it. */
static void test_boulders_clear_forest(void)
{
    static const UnitType SHOOTERS[] = { U_TRIANGLE, U_CATAPULT };
    Army foe = { .n = 1, .p = { unit_at(U_CIRCLE, 0, 14) } };
    for (int i = 0; i < 2; i++) {
        Army one = { .n = 1, .p = { unit_at(SHOOTERS[i], 11, 14) } };
        Sim s; sim_init(&s, 0, &one, &foe, UNIT_DEFS, UNIT_DEFS);
        CHECK(s.map->t[14][14] == T_FOREST);
        s.u[1].x = s.u[0].x + 7 * FIX;
        CHECK(sim_foe_in_reach(&s, &s.u[0]) == (SHOOTERS[i] == U_CATAPULT ? 1 : -1));
    }
}

/* A boulder lands where its target stood: it hurts everyone packed around that
 * spot, and nobody if they have left. A foe too near is safe. */
static void test_boulder_hits_the_ground(void)
{
    Army one = { .n = 1, .p = { unit_at(U_CATAPULT, 5, 12) } };
    Army pair = { .n = 2, .p = { unit_at(U_SQUARE, 0, 12), unit_at(U_SQUARE, 1, 12) } };
    const int full = UNIT_DEFS[U_SQUARE].hp, hurt = full - UNIT_DEFS[U_CATAPULT].dmg;
    for (int leave = 0; leave < 2; leave++) {
        Sim s; sim_init(&s, MAP_PLAINS, &one, &pair, UNIT_DEFS, UNIT_DEFS);
        for (int i = 1; i < 3; i++) { s.u[i].x = s.u[0].x + 9 * FIX; s.u[i].y = s.u[0].y + (i == 1 ? 0 : FIX); }
        sim_step(&s);
        CHECK(s.pr[0].alive && s.pr[0].splash);
        if (leave) s.u[1].x = s.u[2].x = s.u[0].x + 12 * FIX;
        const int32_t stay = s.u[1].x;
        while (s.pr[0].alive) {
            sim_step(&s);
            for (int i = 1; i < 3; i++) { s.u[i].x = stay; s.u[i].y = s.u[0].y + (i == 1 ? 0 : FIX); }
        }
        CHECK(s.u[1].hp == (leave ? full : hurt) && s.u[2].hp == (leave ? full : hurt));
    }
    Sim s; sim_init(&s, MAP_PLAINS, &one, &pair, UNIT_DEFS, UNIT_DEFS);
    s.u[1].x = s.u[2].x = s.u[0].x + UNIT_DEFS[U_CATAPULT].min_range - 1;
    s.u[1].y = s.u[2].y = s.u[0].y;
    CHECK(sim_foe_in_reach(&s, &s.u[0]) == -1);
    const int32_t x = s.u[0].x;
    sim_step(&s);
    CHECK(s.u[0].x == x);                                            /* and it does not walk closer */
}

/* On every map a catapult gets to a foe at the far edge, over River's two-tile
 * crossings too, with none of its four tiles ever on water or a building. */
static void test_catapult_fits_its_path(void)
{
    Army one = { .n = 1, .p = { unit_at(U_CATAPULT, 0, 12) } };
    Army foe = { .n = 1, .p = { unit_at(U_CIRCLE, 0, 12) } };
    for (int map = 0; map < NUM_MAPS; map++) {
        Sim s; sim_init(&s, map, &one, &foe, UNIT_DEFS, UNIT_DEFS);
        const Unit held = s.u[1];
        int dry = 1;
        while (s.outcome == OUTCOME_RUNNING && sim_foe_in_reach(&s, &s.u[0]) < 0) {
            sim_step(&s);
            s.u[1] = held;
            for (int k = 0; k < 4; k++) {
                int x = TILE_OF(s.u[0].x + (k & 1 ? 1 : -1) * FIX / 2), y = TILE_OF(s.u[0].y + (k & 2 ? 1 : -1) * FIX / 2);
                dry &= !tile_blocks_move(s.map->t[y][x]);
            }
        }
        CHECK(dry && s.outcome == OUTCOME_RUNNING && s.u[0].x > MAP_W * FIX / 2);
    }
}

/* any army the code layout can hold, legal or not */
static Army raw_army(void)
{
    Army a = { .n = (int)(rng_next(&rng) % (MAX_PLACED + 1)) };
    for (int k = 0; k < a.n; k++)
        a.p[k] = (Placement){ (uint8_t)(rng_next(&rng) % U_TYPES),
                              (uint8_t)(rng_next(&rng) % HALF_W), (uint8_t)(rng_next(&rng) % MAP_H),
                              (uint8_t)((rng_next(&rng) >> 16) % GOAL_COUNT) };
    return a;
}

/* Imports h after setting its checksum symbol (the last of len) to the one
 * that fits, so the decoder always gets past the checksum. */
static const char *import_with_fitting_checksum(char *h, int len, int *mid, Army *out)
{
    for (int c = 0; c < 32; c++) {
        h[len - 1] = CODE_ALPHABET[c];
        const char *err = army_import(h, NO_BUDGET, mid, out);
        if (!err || !strstr(err, "checksum")) return err;
    }
    CHECK(!"some checksum symbol fits");
    return "no checksum symbol fits";
}

/* Exactly the armies legal at any budget have a code, a code gets in exactly
 * when its army fits the match's budget, and an accepted code re-encodes to
 * itself. Random text almost never passes the checksum, so the inputs are
 * codes of armies (legal ones and raw, mostly illegal ones), then the same
 * code with one symbol changed and a checksum that fits again. */
static void test_decoder_handles_any_code(void)
{
    int accepted = 0;
    for (int i = 0; i < 20000; i++) {
        int map = (int)(rng_next(&rng) % NUM_MAPS);
        Rules any = any_budget(map), mp = multiplayer(map);
        Army a = i % 2 ? army_random(&any, &rng) : raw_army();
        char h[CODE_BUF]; int mid; Army out;
        int len = army_encode(&a, map, h, sizeof h);
        CHECK(!len == !!army_validate(&any, &a));
        if (!len) continue;
        const char *err = army_import(h, MULTIPLAYER_BUDGET, &mid, &out);
        CHECK(!err == !army_validate(&mp, &a));
        CHECK(!army_import(h, NO_BUDGET, &mid, &out) && mid == map && same_army(out, a));

        h[rng_next(&rng) % (uint32_t)(len - 1)] = CODE_ALPHABET[rng_next(&rng) % 32];
        if (import_with_fitting_checksum(h, len, &mid, &out)) continue;
        char back[CODE_BUF];
        CHECK(army_encode(&out, mid, back, sizeof back) == len && !strcmp(back, h));
        accepted++;
    }
    CHECK(accepted > 0);
}

static void test_settings_survive_restart(void)
{
    const char *path = "shapetest.cfg";
    Settings s = { 0 }, back;
    for (int id = 0; id < SET_COUNT; id++) {        /* every value of every setting */
        do {
            settings_cycle(&s, id);
            CHECK(settings_save(&s, path));
            settings_load(&back, path);
            CHECK(!memcmp(&s, &back, sizeof s));
        } while (s.v[id] != 0);
    }
    remove(path);
    settings_load(&back, path);
    CHECK(!memcmp(&back, &(Settings){ 0 }, sizeof back));

    for (int i = 0; i < FIGHT_SPEED_COUNT - 1; i++) settings_cycle(&back, SET_FIGHT_SPEED);
    CHECK(back.v[SET_FIGHT_SPEED] == FIGHT_SPEED_COUNT - 1);
    settings_cycle(&back, SET_FIGHT_SPEED);
    CHECK(back.v[SET_FIGHT_SPEED] == 0);                    /* wraps after the fastest */
}

int main(void)
{
    int longest = 0, wins[OUTCOME_COUNT] = { 0 };
    test_maps_symmetric();
    for (int map = 0; map < NUM_MAPS; map++)
        for (int iter = 0; iter < 40; iter++) test_code_swap(map, &longest, wins);
    test_import_needs_same_map();
    test_import_validates();
    test_column_code_is_short();
    test_canonical_order();
    test_mirror_match();
    test_verdicts();
    test_checksum_covers_state();
    test_sides_mirror_exactly();
    test_unit_order_irrelevant();
    test_no_corner_cutting();
    test_pike_outreaches_sword();
    test_stats_per_team();
    test_cavalry_hunts_archers();
    test_cavalry_skips_unreachable_archers();
    test_flank_order();
    test_flanker_picks_nearer_prey();
    test_dart_orders();
    test_flanker_fights_close_foes();
    test_code_carries_orders();
    test_catapult_takes_four_tiles();
    test_boulders_clear_forest();
    test_boulder_hits_the_ground();
    test_catapult_fits_its_path();
    test_matchups();
    test_start_needs_both_armies();
    test_old_code_refused();
    test_arrows_fit();
    test_approved_shots_land();
    test_decoder_handles_any_code();
    test_settings_survive_restart();
    test_campaign();
    printf("longest code: %d chars | red wins %d, blue wins %d, draws %d\n",
           longest, wins[OUTCOME_RED_WINS], wins[OUTCOME_BLUE_WINS], wins[OUTCOME_DRAW]);
    puts(fail ? "SOME TESTS FAILED" : "all tests passed");
    return fail;
}
