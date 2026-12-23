/*
 * campaign.h - the campaign's rules: levels, points, recruits and the upgrade
 * tree, and the file that keeps your progress. No graphics; test_campaign.c
 * plays it headlessly.
 */
#ifndef CAMPAIGN_H
#define CAMPAIGN_H
#include "sim.h"

#define LEVEL_COUNT 15

typedef struct {
    int  mapid;
    int  pay;       /* points for the first win, at least 1; every further win pays half the one before */
    Army enemy;     /* in its own frame, fights with the normal stats */
} Level;
extern const Level LEVELS[LEVEL_COUNT];

/* every upgrade comes after its parent */
typedef enum {
    UP_NONE = -1,
    UP_CIRCLE_DMG, UP_CIRCLE_HP, UP_CIRCLE_LIMIT, UP_CIRCLE_SPEED,
    UP_SQUARE_LIMIT, UP_SQUARE_RANGE, UP_SQUARE_COOLDOWN, UP_SQUARE_MORE, UP_SQUARE_HEAVY,
    UP_TRIANGLE_LIMIT, UP_TRIANGLE_MORE, UP_TRIANGLE_HEAVY, UP_TRIANGLE_RANGE,
    UP_CATAPULT_LIMIT, UP_CATAPULT_COOLDOWN,
    UP_DART_LIMIT, UP_DART_MORE, UP_DART_HEAVY,
    UP_COUNT
} UpgradeId;

typedef struct {
    const char *name;       /* also in the save file: a renamed upgrade makes old saves unreadable */
    int         price;
    UpgradeId   parent;     /* must be owned first; UP_NONE: open from the start */
    UnitType    type;       /* the unit it changes, by: */
    int         limit;      /* how many more you can own; the first ones unlock the type */
    int         dmg, hp, cooldown, speed, range;   /* added to its UnitDef: a faster attack is a cooldown below 0 */
    int         x, y;       /* its place in the drawn tree, in steps */
} Upgrade;
extern const Upgrade UPGRADES[UP_COUNT];

typedef struct {
    int wins[LEVEL_COUNT];  /* the wins that paid: stops counting once a win is worth nothing */
    int units[U_TYPES];     /* owned, the free ones included */
    int owned[UP_COUNT];    /* 1 if bought */
} Campaign;

void campaign_init(Campaign *c);                        /* a new campaign */

int  campaign_unlocked(const Campaign *c, int level);   /* 1 once the level before it is beaten */
int  campaign_next_pay(const Campaign *c, int level);   /* what the next win on it pays */
int  campaign_win(Campaign *c, int level);              /* counts a win; returns what it paid */
int  campaign_complete(const Campaign *c);              /* 1 once every level is beaten */

/* Everything won minus everything owned. Never stored, so a refund always gives
 * back exactly today's price. */
int  campaign_points(const Campaign *c);

typedef enum {
    UP_OPEN,                /* can be bought now */
    UP_OWNED,
    UP_LOCKED,              /* its parent isn't owned */
    UP_COSTLY,              /* not enough points */
    UP_STATE_COUNT
} UpgradeState;
UpgradeState campaign_upgrade_state(const Campaign *c, UpgradeId id);
/* 0 while its parent is locked too: the tree only shows one locked step ahead. */
int          campaign_upgrade_visible(const Campaign *c, UpgradeId id);

/* A recruit costs what it costs in multiplayer. All four: NULL = done,
 * otherwise why not, and *c is unchanged. */
const char *campaign_recruit(Campaign *c, UnitType type);
const char *campaign_dismiss(Campaign *c, UnitType type);
const char *campaign_buy(Campaign *c, UpgradeId id);
const char *campaign_refund(Campaign *c, UpgradeId id);

int   campaign_limit(const Campaign *c, UnitType type); /* the most you can own; 0: not unlocked */
/* What your army must fit on a level. Reads c->units, so it follows every
 * purchase and must not outlive *c. */
Rules campaign_rules(const Campaign *c, int level);
void  campaign_stats(const Campaign *c, UnitDef out[U_TYPES]);   /* your units' stats, upgrades included */

/* Sets up the level's fight in *s: you are red, the enemy blue. NULL = started,
 * otherwise why not, and *s is untouched. */
const char *campaign_start(const Campaign *c, int level, const Army *mine, Sim *s);

typedef enum {
    LOAD_OK,         /* or there was no file: a new campaign */
    LOAD_REFUNDED,   /* the purchases no longer fit the rules (a price went up): all refunded */
    LOAD_DAMAGED,    /* a new campaign; the file was renamed to <path>.damaged */
    LOAD_COUNT
} LoadResult;
LoadResult campaign_load(Campaign *c, const char *path);
int        campaign_save(const Campaign *c, const char *path);   /* 1 if written; if not, the old file stays */

#endif
