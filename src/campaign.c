/*
 * campaign.c - see campaign.h. The levels and upgrades themselves are in campaign_data.c.
 * The save file is one "name=count" line per level, unit type and upgrade, then
 * "end", so a file that was cut short shows.
 */
#include "campaign.h"
#include <stdio.h>
#include <string.h>

/* What a new campaign has. Free units can't be sold; a type with no limit here
 * is unlocked by an upgrade that raises it. */
static const struct { int free, limit; } RECRUITS[U_TYPES] = {
    [U_CIRCLE] = { 3, 5 },
};

static void refund_all(Campaign *c)
{
    for (int t = 0; t < U_TYPES; t++) c->units[t] = RECRUITS[t].free;
    memset(c->owned, 0, sizeof c->owned);
}

void campaign_init(Campaign *c)
{
    memset(c->wins, 0, sizeof c->wins);
    refund_all(c);
}

int campaign_unlocked(const Campaign *c, int level) { return level == 0 || c->wins[level - 1] > 0; }

int campaign_next_pay(const Campaign *c, int level) { return LEVELS[level].pay >> c->wins[level]; }

int campaign_win(Campaign *c, int level)
{
    int paid = campaign_next_pay(c, level);
    if (paid) c->wins[level]++;
    return paid;
}

/* the last level only unlocks once all the others are beaten */
int campaign_complete(const Campaign *c) { return c->wins[LEVEL_COUNT - 1] > 0; }

int campaign_points(const Campaign *c)
{
    int points = 0;
    for (int l = 0; l < LEVEL_COUNT; l++)
        for (int w = 0; w < c->wins[l]; w++) points += LEVELS[l].pay >> w;
    for (int t = 0; t < U_TYPES; t++) points -= (c->units[t] - RECRUITS[t].free) * UNIT_DEFS[t].cost;
    for (int i = 0; i < UP_COUNT; i++) points -= c->owned[i] * UPGRADES[i].price;
    return points;
}

const char *campaign_recruit(Campaign *c, UnitType type)
{
    if (c->units[type] >= campaign_limit(c, type)) return "no room for more of these";
    if (campaign_points(c) < UNIT_DEFS[type].cost) return "not enough points";
    c->units[type]++;
    return NULL;
}

const char *campaign_dismiss(Campaign *c, UnitType type)
{
    if (c->units[type] <= RECRUITS[type].free) return "you haven't bought any of these";
    c->units[type]--;
    return NULL;
}

UpgradeState campaign_upgrade_state(const Campaign *c, UpgradeId id)
{
    const Upgrade *up = &UPGRADES[id];
    if (c->owned[id])                                   return UP_OWNED;
    if (up->parent != UP_NONE && !c->owned[up->parent]) return UP_LOCKED;
    if (campaign_points(c) < up->price)                 return UP_COSTLY;
    return UP_OPEN;
}

int campaign_upgrade_visible(const Campaign *c, UpgradeId id)
{
    UpgradeId parent = UPGRADES[id].parent;
    return parent == UP_NONE || campaign_upgrade_state(c, parent) != UP_LOCKED;
}

const char *campaign_buy(Campaign *c, UpgradeId id)
{
    static const char *const REFUSED[UP_STATE_COUNT] = {
        [UP_OWNED] = "already owned", [UP_LOCKED] = "buy the upgrade before it first", [UP_COSTLY] = "not enough points",
    };
    const char *refused = REFUSED[campaign_upgrade_state(c, id)];
    if (!refused) c->owned[id] = 1;
    return refused;
}

const char *campaign_refund(Campaign *c, UpgradeId id)
{
    const Upgrade *up = &UPGRADES[id];
    if (!c->owned[id]) return "not owned";
    for (int i = 0; i < UP_COUNT; i++)
        if (c->owned[i] && UPGRADES[i].parent == id) return "refund the upgrades after it first";
    if (up->limit && c->units[up->type] > campaign_limit(c, up->type) - up->limit) return "refund the units it made room for first";
    c->owned[id] = 0;
    return NULL;
}

int campaign_limit(const Campaign *c, UnitType type)
{
    int limit = RECRUITS[type].limit;
    for (int i = 0; i < UP_COUNT; i++)
        if (c->owned[i] && UPGRADES[i].type == type) limit += UPGRADES[i].limit;
    return limit;
}

Rules campaign_rules(const Campaign *c, int level)
{
    return (Rules){ .mapid = LEVELS[level].mapid, .budget = NO_BUDGET, .stock = c->units };
}

void campaign_stats(const Campaign *c, UnitDef out[U_TYPES])
{
    memcpy(out, UNIT_DEFS, sizeof UNIT_DEFS);
    for (int i = 0; i < UP_COUNT; i++) {
        if (!c->owned[i]) continue;
        const Upgrade *up = &UPGRADES[i];
        UnitDef *d = &out[up->type];
        d->dmg      += up->dmg;
        d->hp       += up->hp;
        d->cooldown += up->cooldown;
        d->speed    += up->speed;
        d->range    += up->range;
    }
}

const char *campaign_start(const Campaign *c, int level, const Army *mine, Sim *s)
{
    if (!mine->n) return "place at least one shape first";
    UnitDef stats[U_TYPES];
    campaign_stats(c, stats);
    sim_init(s, LEVELS[level].mapid, mine, &LEVELS[level].enemy, stats, UNIT_DEFS);
    return NULL;
}

/* ------------------------------------------------------------------------ *
 * The save file. Its unit counts are the bought ones, so the free ones can
 * change without touching anyone's purchases.
 * ------------------------------------------------------------------------ */
enum { NAME_CAP = 32, PATH_CAP = 600 };

/* The i-th count in the file and its name there; NULL after the last. */
static int *saved_count(Campaign *saved, int i, char name[NAME_CAP])
{
    if (i < LEVEL_COUNT) { snprintf(name, NAME_CAP, "Level %d", i + 1); return &saved->wins[i]; }
    i -= LEVEL_COUNT;
    if (i < U_TYPES) { snprintf(name, NAME_CAP, "%s", UNIT_DEFS[i].name); return &saved->units[i]; }
    i -= U_TYPES;
    if (i < UP_COUNT) { snprintf(name, NAME_CAP, "%s", UPGRADES[i].name); return &saved->owned[i]; }
    return NULL;
}

static int *find_count(Campaign *saved, const char *wanted)
{
    char name[NAME_CAP];
    int *count;
    for (int i = 0; (count = saved_count(saved, i, name)); i++)
        if (!strcmp(name, wanted)) return count;
    return NULL;
}

/* 1 if every line up to "end" makes sense. A count that isn't there is 0: the
 * file may be older than a level or an upgrade. */
static int read_counts(FILE *f, Campaign *saved)
{
    char line[64], name[NAME_CAP], after;
    int n;
    while (fgets(line, sizeof line, f)) {
        if (!strcmp(line, "end\n")) return 1;
        if (sscanf(line, "%31[^=]=%4d%c", name, &n, &after) != 3 || after != '\n' || n < 0) return 0;
        int *count = find_count(saved, name);
        if (!count) return 0;
        *count = n;
    }
    return 0;
}

/* Buys what was saved by today's rules; 0 if they refuse any of it. */
static int buy_again(Campaign *c, const Campaign *saved)
{
    for (int i = 0; i < UP_COUNT; i++)
        for (int n = 0; n < saved->owned[i]; n++)
            if (campaign_buy(c, i)) return 0;
    for (int t = 0; t < U_TYPES; t++)
        for (int n = 0; n < saved->units[t]; n++)
            if (campaign_recruit(c, t)) return 0;
    return 1;
}

static int move_file(const char *from, const char *to)
{
    remove(to);                        /* Windows won't rename over a file */
    return rename(from, to) == 0;
}

LoadResult campaign_load(Campaign *c, const char *path)
{
    campaign_init(c);
    FILE *f = fopen(path, "r");
    if (!f) return LOAD_OK;
    Campaign saved = { 0 };
    int whole = read_counts(f, &saved);
    fclose(f);
    if (!whole) {
        char aside[PATH_CAP];
        snprintf(aside, sizeof aside, "%s.damaged", path);
        move_file(path, aside);
        return LOAD_DAMAGED;
    }
    for (int l = 0; l < LEVEL_COUNT; l++)
        for (int n = 0; n < saved.wins[l]; n++) campaign_win(c, l);
    if (buy_again(c, &saved)) return LOAD_OK;
    refund_all(c);
    return LOAD_REFUNDED;
}

int campaign_save(const Campaign *c, const char *path)
{
    char fresh[PATH_CAP], name[NAME_CAP];
    snprintf(fresh, sizeof fresh, "%s.new", path);
    FILE *f = fopen(fresh, "w");
    if (!f) return 0;
    Campaign saved = *c;
    for (int t = 0; t < U_TYPES; t++) saved.units[t] -= RECRUITS[t].free;
    int *count;
    for (int i = 0; (count = saved_count(&saved, i, name)); i++) fprintf(f, "%s=%d\n", name, *count);
    fputs("end\n", f);
    int written = !ferror(f);
    return fclose(f) == 0 && written && move_file(fresh, path);
}
