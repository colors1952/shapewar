/*
 * campaign_data.c - what the campaign consists of: its levels and upgrades (see
 * campaign.h). Prices and payouts are first guesses to tune.
 */
#include "campaign.h"

const Level LEVELS[LEVEL_COUNT] = {
    /* three circles too far apart to help each other: keep yours together */
    { MAP_PLAINS, 2, { .n = 3, .p = { { U_CIRCLE, 10,  7, GOAL_NEAREST },
                                      { U_CIRCLE, 10, 12, GOAL_NEAREST },
                                      { U_CIRCLE, 10, 17, GOAL_NEAREST } } } },
    /* too much for three circles: spend the first points on more of them, or better ones */
    { MAP_PLAINS, 4, { .n = 3, .p = { { U_CIRCLE,   12, 11, GOAL_NEAREST },
                                      { U_TRIANGLE,  7, 12, GOAL_NEAREST },
                                      { U_CIRCLE,   12, 13, GOAL_NEAREST } } } },
    /* archers alone: get to all of them quickly, before they shoot you one by one */
    { MAP_PLAINS, 4, { .n = 3, .p = { { U_TRIANGLE,  8,  9, GOAL_NEAREST }, { U_TRIANGLE,  8, 12, GOAL_NEAREST },
                                      { U_TRIANGLE,  8, 15, GOAL_NEAREST } } } },
    /* a pikeman outreaches circles: surround him while his archers are busy */
    { MAP_PLAINS, 4, { .n = 3, .p = { { U_TRIANGLE,  9, 11, GOAL_NEAREST }, { U_SQUARE,   13, 12, GOAL_NEAREST },
                                      { U_TRIANGLE,  9, 13, GOAL_NEAREST } } } },
    /* two crossings, both held: break through one with everything */
    { MAP_RIVER, 5, { .n = 8, .p = { { U_TRIANGLE, 10,  5, GOAL_NEAREST }, { U_CIRCLE,   15,  5, GOAL_NEAREST },
                                     { U_CIRCLE,   15,  6, GOAL_NEAREST }, { U_CIRCLE,   16,  6, GOAL_NEAREST },
                                     { U_CIRCLE,   15, 17, GOAL_NEAREST }, { U_SQUARE,   16, 17, GOAL_NEAREST },
                                     { U_TRIANGLE, 10, 18, GOAL_NEAREST }, { U_CIRCLE,   15, 18, GOAL_NEAREST } } } },
    /* archers on both sides of the woods, each group behind a pikeman: take one at a time */
    { MAP_MEADOW, 5, { .n = 8, .p = { { U_TRIANGLE, 11,  5, GOAL_NEAREST }, { U_SQUARE,   14,  5, GOAL_NEAREST },
                                      { U_TRIANGLE, 11,  6, GOAL_NEAREST }, { U_TRIANGLE, 11,  7, GOAL_NEAREST },
                                      { U_TRIANGLE, 11, 16, GOAL_NEAREST }, { U_TRIANGLE, 11, 17, GOAL_NEAREST },
                                      { U_SQUARE,   14, 17, GOAL_NEAREST }, { U_TRIANGLE, 11, 18, GOAL_NEAREST } } } },
    /* cavalry that goes for your archers and catapults, around whatever stands in front */
    { MAP_PLAINS, 6, { .n = 8, .p = { { U_DART,     12,  4, GOAL_FLANK }, { U_SQUARE,   10, 10, GOAL_NEAREST },
                                      { U_TRIANGLE,  6, 11, GOAL_NEAREST }, { U_TRIANGLE,  6, 12, GOAL_NEAREST },
                                      { U_CIRCLE,   10, 12, GOAL_NEAREST }, { U_TRIANGLE,  6, 13, GOAL_NEAREST },
                                      { U_CIRCLE,   10, 14, GOAL_NEAREST }, { U_DART,     12, 19, GOAL_FLANK } } } },
    /* one gate, held by pikemen, with a catapult behind it that punishes a crowd */
    { MAP_FORTRESS, 6, { .n = 8, .p = { { U_TRIANGLE, 11, 10, GOAL_NEAREST }, { U_SQUARE,   16, 10, GOAL_NEAREST },
                                        { U_TRIANGLE, 11, 11, GOAL_NEAREST }, { U_CIRCLE,   17, 11, GOAL_NEAREST },
                                        { U_CATAPULT,  5, 12, GOAL_NEAREST }, { U_SQUARE,   16, 12, GOAL_NEAREST },
                                        { U_TRIANGLE, 11, 13, GOAL_NEAREST }, { U_SQUARE,   16, 13, GOAL_NEAREST } } } },
    /* two catapults behind a thin line: a tight block gets crushed */
    { MAP_PLAINS, 6, { .n = 9, .p = { { U_CIRCLE,   12,  7, GOAL_NEAREST }, { U_CATAPULT,  5,  8, GOAL_NEAREST },
                                      { U_CIRCLE,   12,  9, GOAL_NEAREST }, { U_CIRCLE,   12, 11, GOAL_NEAREST },
                                      { U_SQUARE,    9, 12, GOAL_NEAREST }, { U_CIRCLE,   12, 13, GOAL_NEAREST },
                                      { U_CIRCLE,   12, 15, GOAL_NEAREST }, { U_CATAPULT,  5, 16, GOAL_NEAREST },
                                      { U_CIRCLE,   12, 17, GOAL_NEAREST } } } },
    /* everything at once */
    { MAP_MEADOW, 8, { .n = 13, .p = { { U_DART,     11,  2, GOAL_FLANK }, { U_TRIANGLE, 12,  9, GOAL_NEAREST },
                                       { U_SQUARE,   16,  9, GOAL_NEAREST }, { U_CIRCLE,   17, 10, GOAL_NEAREST },
                                       { U_TRIANGLE, 12, 11, GOAL_NEAREST }, { U_SQUARE,   16, 11, GOAL_NEAREST },
                                       { U_CATAPULT,  3, 12, GOAL_NEAREST }, { U_TRIANGLE, 12, 13, GOAL_NEAREST },
                                       { U_SQUARE,   16, 13, GOAL_NEAREST }, { U_CIRCLE,   17, 14, GOAL_NEAREST },
                                       { U_TRIANGLE, 12, 15, GOAL_NEAREST }, { U_SQUARE,   16, 15, GOAL_NEAREST },
                                       { U_DART,     11, 21, GOAL_FLANK } } } },
    /* both crossings under catapult fire, with pikemen to hold them: bring something that outranges archers */
    { MAP_RIVER, 8, { .n = 14, .p = { { U_TRIANGLE, 11,  4, GOAL_NEAREST }, { U_TRIANGLE, 11,  5, GOAL_NEAREST },
                                      { U_CIRCLE,   15,  5, GOAL_NEAREST }, { U_SQUARE,   17,  5, GOAL_NEAREST },
                                      { U_TRIANGLE, 11,  6, GOAL_NEAREST }, { U_SQUARE,   17,  6, GOAL_NEAREST },
                                      { U_CATAPULT,  6,  7, GOAL_NEAREST }, { U_TRIANGLE, 11, 17, GOAL_NEAREST },
                                      { U_SQUARE,   17, 17, GOAL_NEAREST }, { U_CATAPULT,  6, 18, GOAL_NEAREST },
                                      { U_TRIANGLE, 11, 18, GOAL_NEAREST }, { U_CIRCLE,   15, 18, GOAL_NEAREST },
                                      { U_SQUARE,   17, 18, GOAL_NEAREST }, { U_TRIANGLE, 11, 19, GOAL_NEAREST } } } },
    /* three darts on each wing go straight for your archers */
    { MAP_PLAINS, 8, { .n = 15, .p = { { U_DART,     13,  3, GOAL_FLANK }, { U_DART,     13,  5, GOAL_FLANK },
                                       { U_DART,     13,  7, GOAL_FLANK }, { U_SQUARE,   12,  9, GOAL_NEAREST },
                                       { U_TRIANGLE,  8, 10, GOAL_NEAREST }, { U_TRIANGLE,  8, 11, GOAL_NEAREST },
                                       { U_SQUARE,   12, 11, GOAL_NEAREST }, { U_TRIANGLE,  8, 12, GOAL_NEAREST },
                                       { U_TRIANGLE,  8, 13, GOAL_NEAREST }, { U_SQUARE,   12, 13, GOAL_NEAREST },
                                       { U_TRIANGLE,  8, 14, GOAL_NEAREST }, { U_SQUARE,   12, 15, GOAL_NEAREST },
                                       { U_DART,     13, 16, GOAL_FLANK }, { U_DART,     13, 18, GOAL_FLANK },
                                       { U_DART,     13, 20, GOAL_FLANK } } } },
    /* the gate again, with three catapults spread out behind it and cavalry waiting */
    { MAP_FORTRESS, 10, { .n = 17, .p = { { U_DART,      9,  7, GOAL_FLANK }, { U_CATAPULT,  5,  8, GOAL_NEAREST },
                                          { U_TRIANGLE, 11,  9, GOAL_NEAREST }, { U_SQUARE,   16,  9, GOAL_NEAREST },
                                          { U_TRIANGLE, 11, 10, GOAL_NEAREST }, { U_CIRCLE,   17, 10, GOAL_NEAREST },
                                          { U_TRIANGLE, 11, 11, GOAL_NEAREST }, { U_SQUARE,   16, 11, GOAL_NEAREST },
                                          { U_CATAPULT,  5, 12, GOAL_NEAREST }, { U_TRIANGLE, 11, 12, GOAL_NEAREST },
                                          { U_SQUARE,   16, 12, GOAL_NEAREST }, { U_TRIANGLE, 11, 13, GOAL_NEAREST },
                                          { U_CIRCLE,   17, 13, GOAL_NEAREST }, { U_TRIANGLE, 11, 14, GOAL_NEAREST },
                                          { U_SQUARE,   16, 14, GOAL_NEAREST }, { U_CATAPULT,  5, 16, GOAL_NEAREST },
                                          { U_DART,      9, 16, GOAL_FLANK } } } },
    /* a full army in two packed lines: shots that splash hit several at once */
    { MAP_PLAINS, 10, { .n = 31, .p = { { U_CIRCLE,   14,  4, GOAL_NEAREST }, { U_SQUARE,   13,  5, GOAL_NEAREST },
                                        { U_CIRCLE,   14,  5, GOAL_NEAREST }, { U_CIRCLE,   14,  6, GOAL_NEAREST },
                                        { U_TRIANGLE,  9,  7, GOAL_NEAREST }, { U_SQUARE,   13,  7, GOAL_NEAREST },
                                        { U_CIRCLE,   14,  7, GOAL_NEAREST }, { U_CIRCLE,   14,  8, GOAL_NEAREST },
                                        { U_TRIANGLE,  9,  9, GOAL_NEAREST }, { U_SQUARE,   13,  9, GOAL_NEAREST },
                                        { U_CIRCLE,   14,  9, GOAL_NEAREST }, { U_CATAPULT,  5, 10, GOAL_NEAREST },
                                        { U_TRIANGLE,  9, 10, GOAL_NEAREST }, { U_TRIANGLE,  9, 11, GOAL_NEAREST },
                                        { U_SQUARE,   13, 11, GOAL_NEAREST }, { U_TRIANGLE,  9, 12, GOAL_NEAREST },
                                        { U_TRIANGLE,  9, 13, GOAL_NEAREST }, { U_SQUARE,   13, 13, GOAL_NEAREST },
                                        { U_CATAPULT,  5, 14, GOAL_NEAREST }, { U_TRIANGLE,  9, 14, GOAL_NEAREST },
                                        { U_CIRCLE,   14, 14, GOAL_NEAREST }, { U_TRIANGLE,  9, 15, GOAL_NEAREST },
                                        { U_SQUARE,   13, 15, GOAL_NEAREST }, { U_CIRCLE,   14, 15, GOAL_NEAREST },
                                        { U_CIRCLE,   14, 16, GOAL_NEAREST }, { U_TRIANGLE,  9, 17, GOAL_NEAREST },
                                        { U_SQUARE,   13, 17, GOAL_NEAREST }, { U_CIRCLE,   14, 17, GOAL_NEAREST },
                                        { U_CIRCLE,   14, 18, GOAL_NEAREST }, { U_SQUARE,   13, 19, GOAL_NEAREST },
                                        { U_CIRCLE,   14, 19, GOAL_NEAREST } } } },
    /* the final battle: everything they have, on every path */
    { MAP_MEADOW, 12, { .n = 27, .p = { { U_DART,     11,  1, GOAL_FLANK }, { U_DART,     11,  2, GOAL_FLANK },
                                        { U_TRIANGLE, 11,  5, GOAL_NEAREST }, { U_SQUARE,   14,  5, GOAL_NEAREST },
                                        { U_CATAPULT,  3,  6, GOAL_NEAREST }, { U_TRIANGLE, 12,  8, GOAL_NEAREST },
                                        { U_SQUARE,   16,  8, GOAL_NEAREST }, { U_TRIANGLE, 12,  9, GOAL_NEAREST },
                                        { U_CIRCLE,   17,  9, GOAL_NEAREST }, { U_TRIANGLE, 12, 10, GOAL_NEAREST },
                                        { U_SQUARE,   16, 10, GOAL_NEAREST }, { U_CIRCLE,   17, 11, GOAL_NEAREST },
                                        { U_CATAPULT,  3, 12, GOAL_NEAREST }, { U_TRIANGLE, 12, 12, GOAL_NEAREST },
                                        { U_SQUARE,   16, 12, GOAL_NEAREST }, { U_TRIANGLE, 12, 13, GOAL_NEAREST },
                                        { U_CIRCLE,   17, 13, GOAL_NEAREST }, { U_TRIANGLE, 12, 14, GOAL_NEAREST },
                                        { U_SQUARE,   16, 14, GOAL_NEAREST }, { U_CIRCLE,   17, 15, GOAL_NEAREST },
                                        { U_TRIANGLE, 12, 16, GOAL_NEAREST }, { U_SQUARE,   16, 16, GOAL_NEAREST },
                                        { U_CATAPULT,  3, 18, GOAL_NEAREST }, { U_TRIANGLE, 11, 18, GOAL_NEAREST },
                                        { U_SQUARE,   14, 18, GOAL_NEAREST }, { U_DART,     11, 21, GOAL_FLANK },
                                        { U_DART,     11, 22, GOAL_FLANK } } } },
};

/* The tree fits the screen from x = -3 to 3 and y = -3 to 3. */
const Upgrade UPGRADES[UP_COUNT] = {
    [UP_CIRCLE_DMG]        = { "Circle damage",    1, UP_NONE,           U_CIRCLE,   .dmg = 1,                  .x =  0, .y = -3 },
    [UP_CIRCLE_HP]         = { "Circle health",    2, UP_CIRCLE_DMG,     U_CIRCLE,   .hp = 10,                  .x =  0, .y = -2 },

    [UP_CIRCLE_LIMIT]      = { "More circles",     2, UP_CIRCLE_HP,      U_CIRCLE,   .limit = 5,                .x =  2, .y = -1 },
    [UP_CIRCLE_SPEED]      = { "Circle speed",     2, UP_CIRCLE_LIMIT,   U_CIRCLE,   .speed = 4,                .x =  3, .y =  0 },

    [UP_SQUARE_LIMIT]      = { "Unlock squares",   2, UP_CIRCLE_HP,      U_SQUARE,   .limit = 3,                .x = -2, .y = -1 },
    [UP_SQUARE_RANGE]      = { "Square range",     2, UP_SQUARE_LIMIT,   U_SQUARE,   .range = FIX / 2,          .x = -3, .y =  0 },
    [UP_SQUARE_COOLDOWN]   = { "Square attacks",   2, UP_SQUARE_RANGE,   U_SQUARE,   .cooldown = -4,            .x = -3, .y =  1 },
    [UP_SQUARE_MORE]       = { "More squares",     2, UP_SQUARE_LIMIT,   U_SQUARE,   .limit = 3,                .x = -1, .y =  0 },
    [UP_SQUARE_HEAVY]      = { "Heavy squares",    2, UP_SQUARE_MORE,    U_SQUARE,   .hp = 80, .speed = -2,     .x = -1, .y =  1 },

    [UP_TRIANGLE_LIMIT]    = { "Unlock triangles", 2, UP_CIRCLE_LIMIT,   U_TRIANGLE, .limit = 4,                .x =  1, .y =  0 },
    [UP_TRIANGLE_MORE]     = { "More triangles",   2, UP_TRIANGLE_LIMIT, U_TRIANGLE, .limit = 4,                .x =  1, .y =  1 },
    [UP_TRIANGLE_HEAVY]    = { "Heavy arrows",     2, UP_TRIANGLE_MORE,  U_TRIANGLE, .dmg = 9, .cooldown = 12,  .x = -1, .y =  2 },
    [UP_TRIANGLE_RANGE]    = { "Triangle range",   2, UP_TRIANGLE_MORE,  U_TRIANGLE, .range = FIX,              .x =  1, .y =  2 },

    [UP_CATAPULT_LIMIT]    = { "Unlock catapults", 2, UP_TRIANGLE_RANGE, U_CATAPULT, .limit = 2,                .x =  1, .y =  3 },
    [UP_CATAPULT_COOLDOWN] = { "Catapult attacks", 3, UP_CATAPULT_LIMIT, U_CATAPULT, .cooldown = -15,           .x = -1, .y =  3 },

    [UP_DART_LIMIT]        = { "Unlock darts",     3, UP_CIRCLE_SPEED,   U_DART,     .limit = 2,                .x =  3, .y =  1 },
    [UP_DART_MORE]         = { "More darts",       2, UP_DART_LIMIT,     U_DART,     .limit = 3,                .x =  3, .y =  2 },
    [UP_DART_HEAVY]        = { "Heavy darts",      3, UP_DART_MORE,      U_DART,     .hp = 60, .speed = -6,     .x =  3, .y =  3 },
};
