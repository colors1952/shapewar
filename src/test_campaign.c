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
        CHECK(campaign_unlocked(&c, l));
        campaign_win(&c, l);
    }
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
    const struct { int level, circles, damage; Army mine; } WINS[] = {
        { 0, 0, 0, { .n = 3, .p = { unit_at(U_CIRCLE, 10, 11), unit_at(U_CIRCLE, 10, 12), unit_at(U_CIRCLE, 10, 13) } } },
        { 1, 2, 0, { .n = 5, .p = { unit_at(U_CIRCLE, 10, 10), unit_at(U_CIRCLE, 10, 11), unit_at(U_CIRCLE, 10, 12),
                                    unit_at(U_CIRCLE, 10, 13), unit_at(U_CIRCLE, 10, 14) } } },
        { 1, 1, 1, { .n = 4, .p = { unit_at(U_CIRCLE, 10, 11), unit_at(U_CIRCLE, 11, 11),
                                    unit_at(U_CIRCLE, 10, 12), unit_at(U_CIRCLE, 11, 12) } } },
    };
    int won[LEVEL_COUNT] = { 0 };
    for (size_t i = 0; i < sizeof WINS / sizeof WINS[0]; i++) {
        const int level = WINS[i].level;
        Campaign c = new_campaign();
        for (int l = 0; l < level; l++) campaign_win(&c, l);
        for (int n = 0; n < WINS[i].circles; n++) CHECK(!campaign_recruit(&c, U_CIRCLE));
        if (WINS[i].damage) CHECK(!campaign_buy(&c, UP_CIRCLE_DMG));
        const Rules r = campaign_rules(&c, level);
        Sim s;
        CHECK(!army_validate(&r, &WINS[i].mine));
        if (!CHECK(!campaign_start(&c, level, &WINS[i].mine, &s))) return;
        while (s.outcome == OUTCOME_RUNNING) sim_step(&s);
        CHECK(s.outcome == OUTCOME_RED_WINS);
        won[level] = 1;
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
    Campaign c = rich_campaign();
    campaign_buy(&c, UP_CIRCLE_DMG);
    campaign_buy(&c, UP_CIRCLE_HP);
    campaign_stats(&c, upgraded);
    const UnitDef *const TABLES[] = { UNIT_DEFS, upgraded };
    for (int k = 0; k < 2; k++)
        for (int by = 0; by < U_TYPES; by++)
            for (int t = 0; t < U_TYPES; t++)
                CHECK(hits_in_a_fight(by, t, TABLES[k]) == hits_to_kill(&TABLES[k][by], &TABLES[k][t]));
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
    want[U_CIRCLE].dmg += 1;
    want[U_CIRCLE].hp  += 10;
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
    test_army_limited_to_owned_units();
    test_upgrades_raise_stats();
    test_save_survives_restart();
    test_damaged_save_is_kept();
    test_impossible_purchases_are_refunded();
    test_level_1_rewards_staying_together();
    test_fight_uses_upgrades();
    test_every_level_is_winnable();
    test_hit_counts_match_fights();
}
