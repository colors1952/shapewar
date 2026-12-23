/* Headless tests of the campaign's rules. */
#include "test.h"
#include "campaign.h"
#include <stdio.h>
#include <string.h>

static int same_campaign(const Campaign *a, const Campaign *b) { return !memcmp(a, b, sizeof *a); }

static Campaign new_campaign(void)
{
    Campaign c;
    campaign_init(&c);
    return c;
}

/* level 1 won until it pays nothing: 3 points */
static Campaign rich_campaign(void)
{
    Campaign c = new_campaign();
    while (campaign_win(&c, 0)) {}
    return c;
}

/* every level won until it pays nothing */
static Campaign finished_campaign(void)
{
    Campaign c = new_campaign();
    for (int l = 0; l < LEVEL_COUNT; l++)
        while (campaign_win(&c, l)) {}
    return c;
}

/* Owns the whole tree, whether or not the levels pay for all of it. */
static Campaign upgraded_campaign(void)
{
    Campaign c = finished_campaign();
    for (int i = 0; i < UP_COUNT; i++) c.owned[i] = 1;
    return c;
}

static void test_levels_are_legal(void)
{
    for (int l = 0; l < LEVEL_COUNT; l++) {
        CHECK(LEVELS[l].pay > 0);
        CHECK(!army_validate(&(Rules){ .mapid = LEVELS[l].mapid, .budget = NO_BUDGET }, &LEVELS[l].enemy));
    }
}

static void test_levels_unlock_in_order(void)
{
    Campaign c = new_campaign();
    for (int l = 0; l < LEVEL_COUNT; l++) {
        for (int after = l + 1; after < LEVEL_COUNT; after++) CHECK(!campaign_unlocked(&c, after));
        CHECK(campaign_unlocked(&c, l) && !campaign_complete(&c));
        campaign_win(&c, l);
    }
    CHECK(campaign_complete(&c));
}

static void test_payouts_halve(void)
{
    Campaign c = new_campaign();
    CHECK(campaign_points(&c) == 0);
    CHECK(campaign_win(&c, 0) == 2 && campaign_points(&c) == 2);
    CHECK(campaign_next_pay(&c, 0) == 1);
    CHECK(campaign_win(&c, 0) == 1 && campaign_points(&c) == 3);
    for (int i = 0; i < 100; i++) CHECK(campaign_win(&c, 0) == 0);
    CHECK(campaign_points(&c) == 3);
}

static void test_refunds_return_to_the_start(void)
{
    const Campaign start = rich_campaign();
    Campaign c = start;
    CHECK(!campaign_recruit(&c, U_CIRCLE) && !campaign_recruit(&c, U_CIRCLE));
    CHECK(c.units[U_CIRCLE] == 5 && campaign_points(&c) == 1);
    CHECK(!campaign_dismiss(&c, U_CIRCLE) && !campaign_dismiss(&c, U_CIRCLE));
    CHECK(same_campaign(&c, &start));

    CHECK(!campaign_buy(&c, UP_CIRCLE_DMG) && !campaign_buy(&c, UP_CIRCLE_HP));
    CHECK(campaign_points(&c) == 0);
    CHECK(!campaign_refund(&c, UP_CIRCLE_HP) && !campaign_refund(&c, UP_CIRCLE_DMG));
    CHECK(same_campaign(&c, &start));
}

static void test_refused_purchases(void)
{
    Campaign c = new_campaign(), before = c;
    CHECK(campaign_recruit(&c, U_CIRCLE) != NULL);       /* no points */
    CHECK(campaign_buy(&c, UP_CIRCLE_DMG) != NULL);
    CHECK(campaign_dismiss(&c, U_CIRCLE) != NULL);       /* the free ones */
    CHECK(campaign_refund(&c, UP_CIRCLE_DMG) != NULL);   /* not owned */
    CHECK(same_campaign(&c, &before));

    c = before = rich_campaign();
    CHECK(campaign_upgrade_state(&c, UP_CIRCLE_HP) == UP_LOCKED && campaign_buy(&c, UP_CIRCLE_HP) != NULL);
    CHECK(campaign_recruit(&c, U_TRIANGLE) != NULL);     /* affordable, not on offer */
    CHECK(same_campaign(&c, &before));

    campaign_recruit(&c, U_CIRCLE);
    campaign_recruit(&c, U_CIRCLE);
    before = c;
    CHECK(campaign_points(&c) >= UNIT_DEFS[U_CIRCLE].cost);
    CHECK(campaign_recruit(&c, U_CIRCLE) != NULL);       /* over the limit */
    CHECK(same_campaign(&c, &before));

    c = rich_campaign();
    campaign_buy(&c, UP_CIRCLE_DMG);
    before = c;
    CHECK(campaign_buy(&c, UP_CIRCLE_DMG) != NULL);      /* owned */
    CHECK(same_campaign(&c, &before));
    campaign_buy(&c, UP_CIRCLE_HP);
    before = c;
    CHECK(campaign_refund(&c, UP_CIRCLE_DMG) != NULL);   /* the other branches from it */
    CHECK(same_campaign(&c, &before));
}

/* An upgrade that raises a limit unlocks a type or makes room for more of it, and
 * can't be refunded from under the units it made room for. */
static void test_limit_upgrades(void)
{
    static const struct { UpgradeId id; UnitType type; int before, after; } RAISES[] = {
        { UP_SQUARE_LIMIT, U_SQUARE, 0, 3 }, { UP_CIRCLE_LIMIT, U_CIRCLE, 5, 10 },
    };
    Campaign start = finished_campaign();
    campaign_buy(&start, UP_CIRCLE_DMG);
    campaign_buy(&start, UP_CIRCLE_HP);
    for (size_t i = 0; i < sizeof RAISES / sizeof RAISES[0]; i++) {
        const UnitType type = RAISES[i].type;
        Campaign c = start;
        c.units[type] = RAISES[i].before;
        const Campaign full = c;
        CHECK(campaign_limit(&c, type) == RAISES[i].before && campaign_recruit(&c, type) != NULL);
        CHECK(!campaign_buy(&c, RAISES[i].id) && campaign_limit(&c, type) == RAISES[i].after);
        CHECK(!campaign_recruit(&c, type) && campaign_refund(&c, RAISES[i].id) != NULL);
        CHECK(!campaign_dismiss(&c, type) && !campaign_refund(&c, RAISES[i].id));
        CHECK(same_campaign(&c, &full));
    }
}

static void test_tree_shows_one_locked_step(void)
{
    static const UpgradeId BOUGHT[] = { UP_CIRCLE_DMG, UP_CIRCLE_HP, UP_SQUARE_LIMIT };
    static const int VISIBLE[][UP_COUNT] = {       /* before buying anything, then after each of those */
        { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1 },
        { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_SQUARE_LIMIT] = 1 },
        { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_SQUARE_LIMIT] = 1,
          [UP_CIRCLE_SPEED] = 1, [UP_TRIANGLE_LIMIT] = 1, [UP_SQUARE_RANGE] = 1, [UP_SQUARE_MORE] = 1 },
        { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_SQUARE_LIMIT] = 1,
          [UP_CIRCLE_SPEED] = 1, [UP_TRIANGLE_LIMIT] = 1, [UP_SQUARE_RANGE] = 1, [UP_SQUARE_MORE] = 1,
          [UP_SQUARE_COOLDOWN] = 1, [UP_SQUARE_HEAVY] = 1 },
    };
    Campaign c = finished_campaign();
    for (size_t n = 0; n < sizeof VISIBLE / sizeof VISIBLE[0]; n++) {
        if (n) CHECK(!campaign_buy(&c, BOUGHT[n - 1]));
        for (int id = 0; id < UP_COUNT; id++) CHECK(campaign_upgrade_visible(&c, id) == VISIBLE[n][id]);
    }
}

/* Loading buys the tree back in order. */
static void test_upgrades_follow_their_parents(void)
{
    for (int i = 0; i < UP_COUNT; i++) CHECK(UPGRADES[i].parent < i);
}

static const char *const SAVE = "shapetest.sav", *const DAMAGED = "shapetest.sav.damaged";

static LoadResult load_text(Campaign *c, const char *text)
{
    FILE *f = fopen(SAVE, "w");
    if (!CHECK(f)) return LOAD_COUNT;
    fputs(text, f);
    fclose(f);
    return campaign_load(c, SAVE);
}

static int file_holds(const char *path, const char *text)
{
    char got[256] = "";
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    got[fread(got, 1, sizeof got - 1, f)] = 0;
    fclose(f);
    return !strcmp(got, text);
}

static void test_save_survives_restart(void)
{
    Campaign c = new_campaign(), back;
    remove(SAVE);
    CHECK(campaign_load(&back, SAVE) == LOAD_OK && same_campaign(&back, &c));   /* no file yet */
    CHECK(campaign_save(&c, SAVE) && campaign_load(&back, SAVE) == LOAD_OK && same_campaign(&back, &c));

    c = rich_campaign();
    campaign_buy(&c, UP_CIRCLE_DMG);
    campaign_buy(&c, UP_CIRCLE_HP);
    CHECK(campaign_save(&c, SAVE) && campaign_load(&back, SAVE) == LOAD_OK && same_campaign(&back, &c));
    campaign_refund(&c, UP_CIRCLE_HP);
    campaign_recruit(&c, U_CIRCLE);
    CHECK(campaign_save(&c, SAVE) && campaign_load(&back, SAVE) == LOAD_OK && same_campaign(&back, &c));
    c = finished_campaign();
    campaign_buy(&c, UP_CIRCLE_DMG);
    campaign_buy(&c, UP_CIRCLE_HP);
    campaign_buy(&c, UP_SQUARE_LIMIT);
    CHECK(!campaign_recruit(&c, U_SQUARE));
    CHECK(campaign_save(&c, SAVE) && campaign_load(&back, SAVE) == LOAD_OK && same_campaign(&back, &c));
    remove(SAVE);
    CHECK(!campaign_save(&c, "no such folder/shapetest.sav"));
}

static void test_damaged_save_is_kept(void)
{
    static const char *const BAD[] = {
        "", "\n", "end", "Level 1=2\n", "Level 1=2\nCirc", "Level 1=\nend\n", "Level 1=-1\nend\n",
        "Level 1=99999999999999999999\nend\n", "Level 1=2 points\nend\n", "Level 0=1\nend\n",
        "Level 99=1\nend\n", "Hexagon=1\nend\n", "=1\nend\n", "\x01\xff\x80 garbage \x02",
        "a line much longer than any that the game itself would ever write to this file=1\nend\n",
    };
    const Campaign fresh = new_campaign();
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        Campaign c;
        CHECK(load_text(&c, BAD[i]) == LOAD_DAMAGED && same_campaign(&c, &fresh));
        CHECK(file_holds(DAMAGED, BAD[i]));
        CHECK(campaign_load(&c, SAVE) == LOAD_OK);       /* it was moved, not copied */
    }
    remove(DAMAGED);
}

/* A price or a limit changed since, or someone edited the file. */
static void test_impossible_purchases_are_refunded(void)
{
    static const char *const IMPOSSIBLE[] = {
        "Level 1=9999\nCircle=2\nCircle damage=1\nCircle health=1\nend\n",   /* costs 5 of 3 points */
        "Level 1=9999\nCircle=3\nend\n",                                      /* over the limit */
        "Level 1=9999\nTriangle=1\nend\n",
        "Level 1=9999\nSquare=1\nend\n",                                      /* not unlocked */
        "Level 1=9999\nCircle health=1\nend\n",                               /* without its parent */
        "Level 1=9999\nCircle damage=2\nend\n",
    };
    const Campaign refunded = rich_campaign();           /* 9999 wins pay no more than 2 */
    for (size_t i = 0; i < sizeof IMPOSSIBLE / sizeof IMPOSSIBLE[0]; i++) {
        Campaign c;
        CHECK(load_text(&c, IMPOSSIBLE[i]) == LOAD_REFUNDED && same_campaign(&c, &refunded));
    }
    remove(SAVE);
}

/* The lesson of level 1: circles that stay together beat the same number spread out. */
static void test_level_1_rewards_staying_together(void)
{
    const Campaign c = new_campaign();
    const Rules r = campaign_rules(&c, 0);
    static const struct { int gap; Outcome outcome; int left; } PLAYS[] = {
        { 1, OUTCOME_RED_WINS, 2 }, { 5, OUTCOME_DRAW, 0 },
    };
    for (size_t i = 0; i < sizeof PLAYS / sizeof PLAYS[0]; i++) {
        Army mine = { .n = 0 };
        Sim s;
        CHECK(campaign_start(&c, 0, &mine, &s) != NULL);     /* nothing placed */
        for (int k = -1; k <= 1; k++) CHECK(army_add(&r, &mine, unit_at(U_CIRCLE, 10, 12 + k * PLAYS[i].gap)));
        if (!CHECK(!campaign_start(&c, 0, &mine, &s))) return;
        while (s.outcome == OUTCOME_RUNNING) sim_step(&s);
        int left = 0;
        for (int u = 0; u < s.nu; u++) left += s.u[u].alive;
        CHECK(s.outcome == PLAYS[i].outcome && left == PLAYS[i].left);
    }
}

/* Every level can be won with what winning the ones before it once each pays for. */
static void test_every_level_is_winnable(void)
{
    const struct { int level, owned[UP_COUNT]; Army mine; } WINS[] = {
        { 0, { 0 },
          { .n = 3, .p = { unit_at(U_CIRCLE, 10, 11), unit_at(U_CIRCLE, 10, 12), unit_at(U_CIRCLE, 10, 13) } } },
        { 1, { 0 },
          { .n = 5, .p = { unit_at(U_CIRCLE, 10, 10), unit_at(U_CIRCLE, 10, 11), unit_at(U_CIRCLE, 10, 12),
                           unit_at(U_CIRCLE, 10, 13), unit_at(U_CIRCLE, 10, 14) } } },
        { 1, { [UP_CIRCLE_DMG] = 1 },
          { .n = 4, .p = { unit_at(U_CIRCLE, 10, 11), unit_at(U_CIRCLE, 11, 11), unit_at(U_CIRCLE, 10, 12),
                           unit_at(U_CIRCLE, 11, 12) } } },
        { 2, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1 },
          { .n = 5, .p = { unit_at(U_CIRCLE, 18, 7), unit_at(U_CIRCLE, 18, 8), unit_at(U_CIRCLE, 18, 9),
                           unit_at(U_CIRCLE, 18, 10), unit_at(U_CIRCLE, 18, 11) } } },
        { 3, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_SQUARE_LIMIT] = 1 },
          { .n = 6, .p = { unit_at(U_CIRCLE, 9, 8), unit_at(U_CIRCLE, 10, 8), unit_at(U_CIRCLE, 9, 11),
                           unit_at(U_CIRCLE, 10, 11), unit_at(U_SQUARE, 13, 11), unit_at(U_CIRCLE, 10, 14) } } },
        { 4, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_SQUARE_LIMIT] = 1 },
          { .n = 7, .p = { unit_at(U_CIRCLE, 9, 9), unit_at(U_SQUARE, 15, 9), unit_at(U_CIRCLE, 9, 10),
                           unit_at(U_CIRCLE, 10, 13), unit_at(U_CIRCLE, 10, 14), unit_at(U_SQUARE, 16, 14),
                           unit_at(U_CIRCLE, 10, 15) } } },
        { 5, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_SQUARE_LIMIT] = 1 },
          { .n = 8, .p = { unit_at(U_SQUARE, 2, 12), unit_at(U_SQUARE, 2, 13), unit_at(U_SQUARE, 2, 14),
                           unit_at(U_CIRCLE, 12, 15), unit_at(U_CIRCLE, 13, 15), unit_at(U_CIRCLE, 11, 16),
                           unit_at(U_CIRCLE, 12, 16), unit_at(U_CIRCLE, 13, 16) } } },
        { 6, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_SQUARE_LIMIT] = 1, [UP_SQUARE_MORE] = 1 },
          { .n = 10, .p = { unit_at(U_CIRCLE, 0, 5), unit_at(U_CIRCLE, 0, 6), unit_at(U_CIRCLE, 0, 7),
                            unit_at(U_CIRCLE, 0, 8), unit_at(U_CIRCLE, 0, 9), unit_at(U_SQUARE, 15, 19),
                            unit_at(U_SQUARE, 16, 19), unit_at(U_SQUARE, 15, 20), unit_at(U_SQUARE, 16, 20),
                            unit_at(U_SQUARE, 16, 21) } } },
        { 7, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
               [UP_SQUARE_LIMIT] = 1, [UP_DART_LIMIT] = 1 },
          { .n = 13, .p = { unit_at(U_CIRCLE, 9, 0), unit_at(U_CIRCLE, 9, 1), unit_at(U_SQUARE, 3, 4),
                            unit_at(U_CIRCLE, 9, 4), unit_at(U_CIRCLE, 9, 7), unit_at(U_CIRCLE, 9, 10),
                            unit_at(U_DART, 13, 11), unit_at(U_CIRCLE, 8, 13), unit_at(U_CIRCLE, 8, 16),
                            unit_at(U_CIRCLE, 9, 19), unit_at(U_SQUARE, 3, 22), unit_at(U_CIRCLE, 8, 22),
                            unit_at(U_CIRCLE, 8, 23) } } },
        { 8, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
               [UP_TRIANGLE_LIMIT] = 1, [UP_TRIANGLE_MORE] = 1, [UP_TRIANGLE_RANGE] = 1 },
          { .n = 18, .p = { unit_at(U_CIRCLE, 2, 0), unit_at(U_CIRCLE, 2, 1), unit_at(U_CIRCLE, 1, 2),
                            unit_at(U_CIRCLE, 3, 2), unit_at(U_CIRCLE, 3, 3), unit_at(U_TRIANGLE, 11, 10),
                            unit_at(U_TRIANGLE, 10, 11), unit_at(U_TRIANGLE, 11, 11), unit_at(U_TRIANGLE, 12, 11),
                            unit_at(U_TRIANGLE, 11, 12), unit_at(U_TRIANGLE, 12, 12), unit_at(U_TRIANGLE, 10, 13),
                            unit_at(U_TRIANGLE, 12, 13), unit_at(U_CIRCLE, 2, 21), unit_at(U_CIRCLE, 1, 22),
                            unit_at(U_CIRCLE, 3, 22), unit_at(U_CIRCLE, 1, 23), unit_at(U_CIRCLE, 3, 23) } } },
        { 9, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
               [UP_TRIANGLE_LIMIT] = 1, [UP_TRIANGLE_MORE] = 1, [UP_DART_LIMIT] = 1, [UP_DART_MORE] = 1 },
          { .n = 14, .p = { unit_at(U_DART, 18, 9), unit_at(U_DART, 0, 12), unit_at(U_DART, 17, 12),
                            unit_at(U_DART, 0, 14), unit_at(U_CIRCLE, 7, 16), unit_at(U_CIRCLE, 8, 16),
                            unit_at(U_CIRCLE, 9, 16), unit_at(U_CIRCLE, 7, 17), unit_at(U_CIRCLE, 8, 17),
                            unit_at(U_CIRCLE, 9, 17), unit_at(U_TRIANGLE, 10, 17), unit_at(U_TRIANGLE, 11, 17),
                            unit_at(U_TRIANGLE, 12, 17), unit_at(U_CIRCLE, 9, 18) } } },
        { 10, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
                [UP_SQUARE_LIMIT] = 1, [UP_TRIANGLE_LIMIT] = 1, [UP_TRIANGLE_MORE] = 1, [UP_TRIANGLE_HEAVY] = 1,
                [UP_DART_LIMIT] = 1 },
          { .n = 19, .p = { unit_at(U_CIRCLE, 8, 0), unit_at(U_CIRCLE, 8, 6), unit_at(U_CIRCLE, 8, 9),
                            unit_at(U_CIRCLE, 8, 12), unit_at(U_CIRCLE, 8, 15), unit_at(U_CIRCLE, 8, 18),
                            unit_at(U_TRIANGLE, 11, 19), unit_at(U_SQUARE, 14, 20), unit_at(U_DART, 6, 21),
                            unit_at(U_DART, 7, 21), unit_at(U_CIRCLE, 8, 21), unit_at(U_TRIANGLE, 9, 21),
                            unit_at(U_TRIANGLE, 10, 21), unit_at(U_TRIANGLE, 11, 21), unit_at(U_SQUARE, 14, 21),
                            unit_at(U_CIRCLE, 7, 22), unit_at(U_SQUARE, 14, 22), unit_at(U_CIRCLE, 7, 23),
                            unit_at(U_CIRCLE, 8, 23) } } },
        { 11, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
                [UP_TRIANGLE_LIMIT] = 1, [UP_TRIANGLE_MORE] = 1, [UP_DART_LIMIT] = 1, [UP_DART_MORE] = 1 },
          { .n = 22, .p = { unit_at(U_CIRCLE, 13, 1), unit_at(U_DART, 17, 1), unit_at(U_CIRCLE, 12, 2),
                            unit_at(U_CIRCLE, 14, 2), unit_at(U_DART, 17, 2), unit_at(U_TRIANGLE, 9, 3),
                            unit_at(U_CIRCLE, 12, 3), unit_at(U_CIRCLE, 14, 3), unit_at(U_DART, 17, 3),
                            unit_at(U_TRIANGLE, 9, 4), unit_at(U_TRIANGLE, 9, 5), unit_at(U_TRIANGLE, 10, 17),
                            unit_at(U_TRIANGLE, 10, 18), unit_at(U_TRIANGLE, 10, 19), unit_at(U_TRIANGLE, 10, 20),
                            unit_at(U_CIRCLE, 13, 20), unit_at(U_CIRCLE, 13, 21), unit_at(U_DART, 16, 21),
                            unit_at(U_CIRCLE, 12, 22), unit_at(U_CIRCLE, 14, 22), unit_at(U_DART, 16, 22),
                            unit_at(U_CIRCLE, 14, 23) } } },
        { 12, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_SQUARE_LIMIT] = 1,
                [UP_SQUARE_RANGE] = 1, [UP_SQUARE_COOLDOWN] = 1, [UP_SQUARE_MORE] = 1, [UP_SQUARE_HEAVY] = 1,
                [UP_TRIANGLE_LIMIT] = 1, [UP_TRIANGLE_MORE] = 1, [UP_TRIANGLE_HEAVY] = 1, [UP_TRIANGLE_RANGE] = 1,
                [UP_CATAPULT_LIMIT] = 1 },
          { .n = 24, .p = { unit_at(U_TRIANGLE, 17, 4), unit_at(U_TRIANGLE, 17, 6), unit_at(U_TRIANGLE, 17, 8),
                            unit_at(U_SQUARE, 17, 9), unit_at(U_SQUARE, 18, 9), unit_at(U_CIRCLE, 12, 10),
                            unit_at(U_TRIANGLE, 17, 10), unit_at(U_CIRCLE, 11, 11), unit_at(U_CIRCLE, 12, 11),
                            unit_at(U_CIRCLE, 14, 11), unit_at(U_CIRCLE, 11, 12), unit_at(U_CIRCLE, 13, 12),
                            unit_at(U_CIRCLE, 14, 12), unit_at(U_TRIANGLE, 17, 12), unit_at(U_SQUARE, 18, 12),
                            unit_at(U_CIRCLE, 10, 13), unit_at(U_CIRCLE, 11, 13), unit_at(U_CIRCLE, 13, 13),
                            unit_at(U_SQUARE, 16, 13), unit_at(U_TRIANGLE, 17, 14), unit_at(U_SQUARE, 17, 15),
                            unit_at(U_SQUARE, 18, 15), unit_at(U_TRIANGLE, 17, 16),
                            unit_at(U_TRIANGLE, 17, 18) } } },
        { 13, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
                [UP_SQUARE_LIMIT] = 1, [UP_SQUARE_RANGE] = 1, [UP_SQUARE_MORE] = 1, [UP_TRIANGLE_LIMIT] = 1,
                [UP_TRIANGLE_MORE] = 1, [UP_TRIANGLE_HEAVY] = 1, [UP_DART_LIMIT] = 1, [UP_DART_MORE] = 1 },
          { .n = 26, .p = { unit_at(U_TRIANGLE, 7, 4), unit_at(U_TRIANGLE, 7, 7), unit_at(U_TRIANGLE, 8, 9),
                            unit_at(U_DART, 3, 10), unit_at(U_DART, 4, 10), unit_at(U_CIRCLE, 7, 10),
                            unit_at(U_CIRCLE, 5, 11), unit_at(U_CIRCLE, 6, 11), unit_at(U_CIRCLE, 7, 11),
                            unit_at(U_SQUARE, 9, 11), unit_at(U_DART, 3, 12), unit_at(U_DART, 4, 12),
                            unit_at(U_CIRCLE, 5, 12), unit_at(U_CIRCLE, 6, 12), unit_at(U_CIRCLE, 7, 12),
                            unit_at(U_SQUARE, 9, 12), unit_at(U_CIRCLE, 5, 13), unit_at(U_CIRCLE, 6, 13),
                            unit_at(U_CIRCLE, 7, 13), unit_at(U_SQUARE, 9, 13), unit_at(U_DART, 4, 14),
                            unit_at(U_TRIANGLE, 8, 14), unit_at(U_TRIANGLE, 6, 22), unit_at(U_TRIANGLE, 7, 22),
                            unit_at(U_TRIANGLE, 8, 22), unit_at(U_TRIANGLE, 7, 23) } } },
        { 14, { [UP_CIRCLE_DMG] = 1, [UP_CIRCLE_HP] = 1, [UP_CIRCLE_LIMIT] = 1, [UP_CIRCLE_SPEED] = 1,
                [UP_SQUARE_LIMIT] = 1, [UP_SQUARE_RANGE] = 1, [UP_SQUARE_COOLDOWN] = 1, [UP_SQUARE_MORE] = 1,
                [UP_SQUARE_HEAVY] = 1, [UP_TRIANGLE_LIMIT] = 1, [UP_TRIANGLE_MORE] = 1, [UP_TRIANGLE_RANGE] = 1,
                [UP_CATAPULT_LIMIT] = 1, [UP_DART_LIMIT] = 1, [UP_DART_MORE] = 1, [UP_DART_HEAVY] = 1 },
          { .n = 26, .p = { unit_at(U_CIRCLE, 0, 7), unit_at(U_DART, 1, 7), unit_at(U_SQUARE, 14, 7),
                            unit_at(U_DART, 19, 7), unit_at(U_CIRCLE, 1, 9), unit_at(U_CIRCLE, 0, 10),
                            unit_at(U_SQUARE, 13, 10), unit_at(U_SQUARE, 15, 10), unit_at(U_CIRCLE, 1, 11),
                            unit_at(U_CIRCLE, 1, 12), unit_at(U_CIRCLE, 0, 13), unit_at(U_SQUARE, 14, 13),
                            unit_at(U_CIRCLE, 19, 14), unit_at(U_CIRCLE, 0, 16), unit_at(U_SQUARE, 13, 16),
                            unit_at(U_SQUARE, 15, 16), unit_at(U_CIRCLE, 0, 17), unit_at(U_DART, 1, 17),
                            unit_at(U_DART, 2, 18), unit_at(U_CIRCLE, 0, 19), unit_at(U_TRIANGLE, 5, 21),
                            unit_at(U_TRIANGLE, 6, 21), unit_at(U_TRIANGLE, 7, 21), unit_at(U_TRIANGLE, 5, 23),
                            unit_at(U_TRIANGLE, 6, 23), unit_at(U_TRIANGLE, 7, 23) } } },
    };
    int won[LEVEL_COUNT] = { 0 };
    for (size_t i = 0; i < sizeof WINS / sizeof WINS[0]; i++) {
        const int level = WINS[i].level;
        const Army *mine = &WINS[i].mine;
        Campaign c = new_campaign();
        for (int l = 0; l < level; l++) campaign_win(&c, l);
        for (int id = 0; id < UP_COUNT; id++)
            if (WINS[i].owned[id]) CHECK(!campaign_buy(&c, id));
        int need[U_TYPES] = { 0 };
        for (int k = 0; k < mine->n; k++) need[mine->p[k].type]++;
        for (int t = 0; t < U_TYPES; t++)
            for (int n = c.units[t]; n < need[t]; n++) CHECK(!campaign_recruit(&c, t));
        const Rules r = campaign_rules(&c, level);
        Sim s;
        CHECK(!army_validate(&r, mine));
        if (!CHECK(!campaign_start(&c, level, mine, &s))) return;
        while (s.outcome == OUTCOME_RUNNING) sim_step(&s);
        if (CHECK(s.outcome == OUTCOME_RED_WINS)) won[level] = 1;
        else printf("army %d no longer wins level %d\n", (int)i, level + 1);
    }
    for (int l = 0; l < LEVEL_COUNT; l++) CHECK(won[l]);
}

/* the hits a target standing still takes to die in a real fight */
static int hits_in_a_fight(UnitType by, UnitType target, const UnitDef stats[U_TYPES])
{
    UnitDef sturdy[U_TYPES], still[U_TYPES];
    memcpy(sturdy, stats, sizeof sturdy);
    memcpy(still, stats, sizeof still);
    sturdy[by].hp = INT16_MAX;
    still[target].speed = 0;
    const Army red = { .n = 1, .p = { unit_at(by, 8, 12) } }, blue = { .n = 1, .p = { unit_at(target, 8, 12) } };
    Sim s;
    sim_init(&s, MAP_PLAINS, &red, &blue, sturdy, still);
    int hits = 0;
    while (s.outcome == OUTCOME_RUNNING) {
        const int hp = s.u[1].hp;
        sim_step(&s);
        hits += s.u[1].hp < hp;
    }
    CHECK(s.outcome == OUTCOME_RED_WINS);
    return hits;
}

/* What the unit card says about hits is what happens. */
static void test_hit_counts_match_fights(void)
{
    UnitDef upgraded[U_TYPES];
    const Campaign c = upgraded_campaign();
    campaign_stats(&c, upgraded);
    const UnitDef *const TABLES[] = { UNIT_DEFS, upgraded };
    for (int k = 0; k < 2; k++)
        for (int by = 0; by < U_TYPES; by++)
            for (int t = 0; t < U_TYPES; t++)
                CHECK(hits_in_a_fight(by, t, TABLES[k]) == hits_to_kill(&TABLES[k][by], &TABLES[k][t]));
}

/* sim_init asserts this, but not under -DNDEBUG. */
static void test_upgraded_shots_fit(void)
{
    UnitDef upgraded[U_TYPES];
    const Campaign c = upgraded_campaign();
    campaign_stats(&c, upgraded);
    CHECK(sim_max_shots(upgraded) + sim_max_shots(UNIT_DEFS) <= MAX_PROJ);
}

static void test_fight_uses_upgrades(void)
{
    Campaign c = rich_campaign();
    campaign_buy(&c, UP_CIRCLE_DMG);
    const Army mine = { .n = 1, .p = { unit_at(U_CIRCLE, 10, 12) } };
    Sim s;
    if (!CHECK(!campaign_start(&c, 0, &mine, &s))) return;
    CHECK(s.stats[TEAM_RED][U_CIRCLE].dmg == UNIT_DEFS[U_CIRCLE].dmg + 1);
    CHECK(s.stats[TEAM_BLUE][U_CIRCLE].dmg == UNIT_DEFS[U_CIRCLE].dmg);
}

static void test_army_limited_to_owned_units(void)
{
    Campaign c = rich_campaign();
    const Rules r = campaign_rules(&c, 0);
    Army a = { .n = 0 };
    for (int y = 0; y < 3; y++) CHECK(army_add(&r, &a, unit_at(U_CIRCLE, 0, y)));
    CHECK(!army_add(&r, &a, unit_at(U_CIRCLE, 0, 3)));
    CHECK(!army_add(&r, &a, unit_at(U_TRIANGLE, 0, 3)));
    campaign_recruit(&c, U_CIRCLE);
    CHECK(army_add(&r, &a, unit_at(U_CIRCLE, 0, 3)));
    campaign_dismiss(&c, U_CIRCLE);
    CHECK(army_validate(&r, &a) != NULL);
    CHECK(army_refit(&r, &a) == 1 && a.n == 3);
}

static void test_upgrades_raise_stats(void)
{
    Campaign c = rich_campaign();
    UnitDef stats[U_TYPES], want[U_TYPES];
    memcpy(want, UNIT_DEFS, sizeof want);
    campaign_stats(&c, stats);
    CHECK(!memcmp(stats, want, sizeof want));
    campaign_buy(&c, UP_CIRCLE_DMG);
    campaign_buy(&c, UP_CIRCLE_HP);
    static const UpgradeId SOME[] = { UP_CIRCLE_SPEED, UP_SQUARE_RANGE, UP_SQUARE_COOLDOWN };
    for (size_t i = 0; i < sizeof SOME / sizeof SOME[0]; i++) c.owned[SOME[i]] = 1;
    want[U_CIRCLE].dmg      += 1;
    want[U_CIRCLE].hp       += 10;
    want[U_CIRCLE].speed    += 4;
    want[U_SQUARE].range    += FIX / 2;
    want[U_SQUARE].cooldown -= 4;
    campaign_stats(&c, stats);
    CHECK(!memcmp(stats, want, sizeof want));
}

void test_campaign(void)
{
    test_levels_are_legal();
    test_levels_unlock_in_order();
    test_payouts_halve();
    test_refunds_return_to_the_start();
    test_refused_purchases();
    test_limit_upgrades();
    test_tree_shows_one_locked_step();
    test_upgrades_follow_their_parents();
    test_army_limited_to_owned_units();
    test_upgrades_raise_stats();
    test_save_survives_restart();
    test_damaged_save_is_kept();
    test_impossible_purchases_are_refunded();
    test_level_1_rewards_staying_together();
    test_fight_uses_upgrades();
    test_every_level_is_winnable();
    test_hit_counts_match_fights();
    test_upgraded_shots_fit();
}
