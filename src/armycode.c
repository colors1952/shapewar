#include "armycode.h"
#include <ctype.h>
#include <string.h>

const char CODE_ALPHABET[33] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* Bump on any change to the layout (which the maps, the unit types and costs
 * and MULTIPLAYER_BUDGET are part of) or to how a fight plays out, so a code from
 * another build is refused by name instead of misread or fought differently.
 * The first symbol is the version. Up to version 2 it was the top two bits of
 * that symbol, so those codes all start below symbol 24; from version 3 on,
 * versions count up from 24. That leaves versions 3 to 9: the last symbol is
 * kept to mean "a longer version field follows" for when they run out.
 * 1: line of sight did not yet follow the arrow's path. 2: one fixed-width
 * field per unit. 3: three unit types, the square had a sword's reach and
 * walked faster, and the triangle shot a tile shorter. 4: darts took no orders
 * and rode straight at the archers, and the square had more hp. 5: a count and
 * the gaps between units, per type. 6: no catapults. */
#define CODE_VERSION 7

enum { CHAR_BITS = 5, SYMBOLS = 1 << CHAR_BITS };
enum { FIRST_SYMBOL_VERSION = 3, FIRST_VERSION_SYM = 24, ESCAPE_SYM = SYMBOLS - 1,
       VERSION_SYM = FIRST_VERSION_SYM + CODE_VERSION - FIRST_SYMBOL_VERSION };

_Static_assert(VERSION_SYM < ESCAPE_SYM, "CODE_VERSION does not fit the first symbol");

/* ---- arithmetic coder ------------------------------------------------------
 * The symbols after the version are the digits of one base-32 fraction. Every
 * choice narrows the interval it may lie in, in proportion to the chosen
 * option's weight, so a likely choice costs a small part of a bit. coder_choose
 * runs both ways, so the layout is written down once, in code_army. */
enum { WINDOW = 12, MAX_SYMS = CODE_BUF + WINDOW, MAX_OPTIONS = 256 };
#define FULL_RANGE (1ull << (WINDOW * CHAR_BITS))

typedef struct {
    uint8_t  sym[MAX_SYMS];   /* encoding: the interval's low end. decoding: the code */
    int      pos;             /* range and offset count units of symbol pos + WINDOW - 1 */
    uint64_t range;           /* the interval's width */
    uint64_t offset;          /* decoding: how far into the interval the code lies */
    int      decoding, over;  /* over: ran out of symbols, so the result is no good */
} Coder;

static void coder_add(Coder *c, uint64_t v)
{
    for (int i = c->pos + WINDOW - 1; v; i--) {
        v += c->sym[i];
        c->sym[i] = v % SYMBOLS;
        v /= SYMBOLS;
    }
}

static uint64_t coder_window(const Coder *c)
{
    uint64_t v = 0;
    for (int i = 0; i < WINDOW; i++) v = v * SYMBOLS + c->sym[c->pos + i];
    return v;
}

static void coder_start(Coder *c, int decoding)
{
    c->pos = 1;               /* symbol 0 is the version */
    c->range = FULL_RANGE;
    c->decoding = decoding;
    c->offset = coder_window(c);
}

/* Encoding: writes choice. Decoding: ignores it. Returns the choice made, which
 * always has a weight above 0, however damaged the code. */
static int coder_choose(Coder *c, const uint64_t *weight, int n, int choice)
{
    uint64_t total = 0, below = 0;
    for (int i = 0; i < n; i++) total += weight[i];
    uint64_t unit = c->range / total;
    if (c->decoding) {
        uint64_t at = c->offset / unit;
        if (at >= total) at = total - 1;
        for (choice = 0; at - below >= weight[choice]; choice++) below += weight[choice];
        c->offset -= below * unit;
    } else {
        for (int i = 0; i < choice; i++) below += weight[i];
        coder_add(c, below * unit);
    }
    c->range = unit * weight[choice];
    while (c->range < FULL_RANGE / SYMBOLS) {
        c->range *= SYMBOLS;
        if (c->pos + WINDOW == MAX_SYMS) { c->over = 1; continue; }
        c->offset = c->offset * SYMBOLS + c->sym[c->pos + WINDOW];
        c->pos++;
    }
    return choice;
}

/* one of 0 .. n-1, all equally likely */
static int coder_uniform(Coder *c, int n, int choice)
{
    uint64_t weight[MAX_OPTIONS];
    for (int i = 0; i < n; i++) weight[i] = 1;
    return coder_choose(c, weight, n, choice);
}

/* Moves to the number in the interval with the fewest digits; the decoder reads
 * 0s past the end. Returns how many symbols that takes. */
static int coder_finish(Coder *c)
{
    uint64_t low = coder_window(c), round = FULL_RANGE;
    while ((-low & (round - 1)) >= c->range) round /= SYMBOLS;
    coder_add(c, -low & (round - 1));
    int n = c->pos + WINDOW;
    while (n > 1 && !c->sym[n - 1]) n--;
    return n;
}

/* ---- the layout ------------------------------------------------------------
 * An army is sent as its map, what it costs, how many units of each type that
 * buys, then a walk over the army's own half, column by column from the back
 * edge: is there a unit on this tile, and which? The weights expect armies that
 * spend the whole multiplayer budget on lines and blocks, the same in the top
 * and bottom half, and adjust to the army as it unfolds. They only affect how
 * short a code is: any legal army has one. */
typedef struct { uint8_t owner, goal; } Slot;   /* owner: 1 + the unit's type, 0 for none */
typedef Slot Grid[MAP_H][HALF_W];

enum { FULL_BUDGET_WEIGHT = 8 };   /* against 1 for any other cost */
enum { SAME_TYPE_WEIGHT = 12 };    /* against 1 for a type other than its neighbour's */
enum { PULL = 6 };                 /* how much likelier each neighbour makes a unit */
enum { PRIOR = 32 };               /* how many tiles it takes to outweigh those odds */
enum { NEIGHBOURS = 4 };

static int max_cost(void)
{
    int most = 0;
    for (int t = 0; t < U_TYPES; t++)
        if (UNIT_DEFS[t].cost > most) most = UNIT_DEFS[t].cost;
    return MAX_PLACED * most;
}

/* Costs decide most of the counts: type 0 costs 1 and takes what is left. Whether
 * there are any of a type comes first, so types an army lacks cost a bit each. */
static void code_counts(Coder *c, int count[U_TYPES])
{
    int left = 0;
    for (int t = 0; t < U_TYPES; t++) left += count[t] * UNIT_DEFS[t].cost;
    if (coder_choose(c, (uint64_t[]){ 1, FULL_BUDGET_WEIGHT }, 2, left == MULTIPLAYER_BUDGET))
        left = MULTIPLAYER_BUDGET;
    else
        left = 1 + coder_uniform(c, max_cost(), left - 1);
    for (int t = U_TYPES - 1; t > 0; t--) {
        int most = left / UNIT_DEFS[t].cost;
        if (!most || !coder_uniform(c, 2, count[t] > 0)) { count[t] = 0; continue; }
        count[t] = 1 + coder_uniform(c, most, count[t] - 1);
        left -= count[t] * UNIT_DEFS[t].cost;
    }
    count[0] = left;
}

/* The tiles that hint at what stands on (x, y): the two above it, the one behind
 * it and its mirror image in the top half. All come earlier in the walk; owner
 * is 0 for one that does not. */
static void neighbours(Grid grid, int x, int y, uint8_t owner[NEIGHBOURS])
{
    int mirror = MAP_H - 1 - y;
    owner[0] = y > 0 ? grid[y - 1][x].owner : 0;
    owner[1] = y > 1 ? grid[y - 2][x].owner : 0;
    owner[2] = x > 0 ? grid[y][x - 1].owner : 0;
    owner[3] = mirror < y ? grid[mirror][x].owner : 0;
}

/* like: the owner whose type is expected again, 0 for none */
static int code_type(Coder *c, const int count[U_TYPES], int like, int type)
{
    uint64_t weight[U_TYPES];
    for (int t = 0; t < U_TYPES; t++)
        weight[t] = (uint64_t)count[t] * (t + 1 == like ? SAME_TYPE_WEIGHT : 1);
    return coder_choose(c, weight, U_TYPES, type);
}

/* seen: how many units of this type so far do not / do keep its default goal */
static Goal code_goal(Coder *c, Goal usual, uint64_t seen[2], Goal goal)
{
    if (usual == GOAL_NEAREST) return GOAL_NEAREST;   /* takes no orders */
    int keeps = coder_choose(c, (uint64_t[]){ 1 + 2 * seen[0], 3 + 2 * seen[1] }, 2, goal == usual);
    seen[keeps]++;
    return keeps ? usual : GOAL_NEAREST;
}

/* Encoding: reads grid. Decoding: fills it in. Uses up count. */
static void code_units(Coder *c, const Map *m, Grid grid, int count[U_TYPES])
{
    uint64_t seen[1 << NEIGHBOURS][2] = { { 0 } };   /* [which neighbours][is there a unit] */
    uint64_t goals_seen[U_TYPES][2] = { { 0 } };
    int units = 0, tiles = 0;                         /* still to come */
    for (int t = 0; t < U_TYPES; t++) units += count[t];
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < HALF_W; x++) tiles += !tile_blocks_move(m->t[y][x]);

    for (int cell = 0; units; cell++) {
        int x = cell / MAP_H, y = cell % MAP_H;
        if (tile_blocks_move(m->t[y][x])) continue;

        uint8_t owner[NEIGHBOURS];
        neighbours(grid, x, y, owner);
        int around = 0, like = 0;
        uint64_t yes = (uint64_t)units, no = (uint64_t)(tiles - units);
        for (int i = 0; i < NEIGHBOURS; i++) {
            if (!owner[i]) continue;
            around |= 1 << i;
            yes *= PULL;
            if (!like) like = owner[i];
        }
        uint64_t *past = seen[around], odds = yes + no;
        uint64_t weight[2] = { PRIOR * no + past[0] * odds, PRIOR * yes + past[1] * odds };
        if (!no) weight[0] = 0;                       /* every tile left holds a unit */
        Slot *here = &grid[y][x];
        int unit = coder_choose(c, weight, 2, here->owner != 0);
        past[unit]++;
        tiles--;
        if (!unit) continue;

        int type = code_type(c, count, like, here->owner - 1);
        Goal goal = code_goal(c, UNIT_DEFS[type].goal, goals_seen[type], here->goal);
        *here = (Slot){ (uint8_t)(type + 1), (uint8_t)goal };
        count[type]--;
        units--;
    }
}

/* odd weights: any single-character typo changes the sum */
static unsigned checksum(const uint8_t *sym, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) sum += sym[i] * (unsigned)(2 * i + 1);
    return sum % SYMBOLS;
}

int army_encode(const Army *a, int mapid, char *out, size_t cap)
{
    if (mapid < 0 || mapid >= NUM_MAPS || army_validate(&(Rules){ .mapid = mapid, .budget = NO_BUDGET }, a)) return 0;
    Grid grid = { { { 0 } } };
    int count[U_TYPES] = { 0 };
    for (int i = 0; i < a->n; i++) {
        const Placement *p = &a->p[i];
        grid[p->y][p->x] = (Slot){ (uint8_t)(p->type + 1), p->goal };
        count[p->type]++;
    }
    Coder c = { .sym = { VERSION_SYM } };
    coder_start(&c, 0);
    coder_uniform(&c, NUM_MAPS, mapid);
    code_counts(&c, count);
    code_units(&c, map_get(mapid), grid, count);

    int n = coder_finish(&c);
    if (c.over || (size_t)n + 2 > cap) return 0;
    for (int i = 0; i < n; i++) out[i] = CODE_ALPHABET[c.sym[i]];
    out[n] = CODE_ALPHABET[checksum(c.sym, n)];
    out[n + 1] = 0;
    return n + 1;
}

/* the army in canonical order, read off the grid */
static void army_of(Grid grid, Army *a)
{
    a->n = 0;
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < HALF_W; x++) {
            Slot u = grid[y][x];
            if (u.owner) a->p[a->n++] = (Placement){ (uint8_t)(u.owner - 1), (uint8_t)x, (uint8_t)y, u.goal };
        }
}

/* every rule but the budget, which army_import adds: the re-encode at the end
 * refuses any army that is not legal on its map */
static const char *army_decode(const char *s, int *mapid, Army *a)
{
    Coder c = { 0 };
    int nv = 0;
    for (; *s; s++) {
        int ch = toupper((unsigned char)*s);
        if (isspace(ch) || ch == '-') continue;
        if (ch == 'O') ch = '0';
        if (ch == 'I' || ch == 'L') ch = '1';
        const char *p = strchr(CODE_ALPHABET, ch);
        if (!p) return "code contains an invalid character";
        if (nv >= CODE_BUF - 1) return "code too long";
        c.sym[nv++] = (uint8_t)(p - CODE_ALPHABET);
    }

    int n = nv - 1;                       /* last symbol is the checksum */
    if (n < 1) return "code too short";
    if (checksum(c.sym, n) != c.sym[n]) return "checksum mismatch - typo or truncated copy?";
    if (c.sym[0] < VERSION_SYM) return "code is from an older version of Shapewar";
    if (c.sym[0] > VERSION_SYM) return "code is from a newer version of Shapewar";
    c.sym[n] = 0;

    int count[U_TYPES] = { 0 }, total = 0;
    coder_start(&c, 1);
    int map = coder_uniform(&c, NUM_MAPS, 0);
    code_counts(&c, count);
    for (int t = 0; t < U_TYPES; t++) total += count[t];
    if (total > MAX_PLACED) return "code has too many units";
    Grid grid = { { { 0 } } };
    code_units(&c, map_get(map), grid, count);
    army_of(grid, a);

    /* any other digits in the same interval would give one army two codes */
    char back[CODE_BUF];
    if (army_encode(a, map, back, sizeof back) != nv) return "code is malformed";
    for (int i = 0; i < n; i++)
        if (back[i] != CODE_ALPHABET[c.sym[i]]) return "code is malformed";
    *mapid = map;
    return NULL;
}

const char *army_import(const char *text, int budget, int *mapid, Army *a)
{
    const char *err = army_decode(text, mapid, a);
    if (err) return err;
    return army_validate(&(Rules){ .mapid = *mapid, .budget = budget }, a);
}
