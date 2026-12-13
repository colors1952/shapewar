#include "armycode.h"
#include <ctype.h>
#include <string.h>

const char CODE_ALPHABET[33] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* Bump on any change to the layout or to how a fight plays out, so a code from
 * another build is refused by name instead of misread or fought differently.
 * The first symbol is the version. Up to version 2 it was the top two bits of
 * that symbol, so those codes all start below symbol 24; from version 3 on,
 * versions count up from 24. That leaves versions 3 to 9: the last symbol is
 * kept to mean "a longer version field follows" for when they run out.
 * 1: line of sight did not yet follow the arrow's path. 2: one fixed-width
 * field per unit. 3: three unit types, the square had a sword's reach and
 * walked faster, and the triangle shot a tile shorter. */
#define CODE_VERSION 4
#define MAX_CHARS 128   /* longest accepted input, checksum included */

enum { CHAR_BITS = 5, MAP_BITS = 4, COUNT_BITS = 5, K_BITS = 3, K_MAX = (1 << K_BITS) - 1 };
enum { FIRST_SYMBOL_VERSION = 3, FIRST_VERSION_SYM = 24, ESCAPE_SYM = (1 << CHAR_BITS) - 1,
       VERSION_SYM = FIRST_VERSION_SYM + CODE_VERSION - FIRST_SYMBOL_VERSION };
enum { SLOTS = HALF_W * MAP_H };
/* worst case: every type's gaps sent with the largest k (the encoder picks a cheaper one) */
enum { MAX_BITS = CHAR_BITS + MAP_BITS + U_TYPES * (COUNT_BITS + K_BITS + (SLOTS >> K_MAX))
                  + MAX_PLACED * (K_MAX + 1) };
enum { MAX_DATA_CHARS = (MAX_BITS + CHAR_BITS - 1) / CHAR_BITS };

_Static_assert(VERSION_SYM < ESCAPE_SYM,           "CODE_VERSION does not fit the first symbol");
_Static_assert(NUM_MAPS <= 1 << MAP_BITS,          "map id does not fit MAP_BITS");
_Static_assert(MAX_PLACED < 1 << COUNT_BITS,       "unit count does not fit COUNT_BITS");
_Static_assert(MAX_DATA_CHARS + 2 <= CODE_BUF,     "largest code does not fit CODE_BUF");
_Static_assert(MAX_DATA_CHARS < MAX_CHARS,         "largest code does not fit MAX_CHARS");

/* A bit stream stored directly as base32 symbols (CHAR_BITS bits each).
 * Reading past the end gives 0 bits and sets `over`. */
typedef struct { uint8_t sym[MAX_CHARS]; int nbits, pos, over; } Bits;

static void put(Bits *b, unsigned v, int n)
{
    while (n--) {
        int i = b->nbits++;
        if ((v >> n) & 1) b->sym[i / CHAR_BITS] |= (uint8_t)(1 << (CHAR_BITS - 1 - i % CHAR_BITS));
    }
}
static unsigned get(Bits *b, int n)
{
    unsigned v = 0;
    while (n--) {
        if (b->pos >= b->nbits) { b->over = 1; v <<= 1; continue; }
        int i = b->pos++;
        v = (v << 1) | ((b->sym[i / CHAR_BITS] >> (CHAR_BITS - 1 - i % CHAR_BITS)) & 1);
    }
    return v;
}

/* Rice code: v >> k in unary (that many 1s, then a 0), then the low k bits */
static void put_rice(Bits *b, unsigned v, int k)
{
    for (unsigned q = v >> k; q; q--) put(b, 1, 1);
    put(b, 0, 1);
    put(b, v & ((1u << k) - 1), k);
}
static unsigned get_rice(Bits *b, int k)
{
    unsigned q = 0;
    while (get(b, 1)) q++;       /* ends at the latest at the end of the code */
    return (q << k) | get(b, k);
}
static int rice_bits(unsigned v, int k) { return (int)(v >> k) + 1 + k; }

/* odd weights: any single-character typo changes the sum */
static unsigned checksum(const uint8_t *sym, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) sum += sym[i] * (unsigned)(2 * i + 1);
    return sum & 31;
}

/* ---- the units, as one set of slots per type -------------------------------
 * A slot is a tile of the army's own half, numbered column by column from the
 * back edge forward (unlike place_cell, which counts row by row). own[y][x]
 * is 1 + the type standing on tile (x, y), 0 for none. Type t's units are a
 * set of the slots it may still use: those its feet can stand on and no
 * earlier type took. Each unit is sent as the number of usable slots skipped
 * since the previous one. A line along a column (the usual front line) is
 * then all 0s; k is picked per type to fit how spread out its units are. */
typedef uint8_t Owners[MAP_H][HALF_W];

static int slot_x(int c) { return c / MAP_H; }
static int slot_y(int c) { return c % MAP_H; }
static uint8_t *owner(Owners own, int c) { return &own[slot_y(c)][slot_x(c)]; }

/* the first slot after c that type t may use, or SLOTS */
static int next_usable(const Map *m, Owners own, int t, int c)
{
    for (c++; c < SLOTS; c++) {
        int o = *owner(own, c);
        if (!tile_blocks_move(m->t[slot_y(c)][slot_x(c)]) && (o == 0 || o > t)) return c;
    }
    return SLOTS;
}

static void put_type(Bits *b, const Map *m, Owners own, int t)
{
    unsigned gap[MAX_PLACED];
    int n = 0, skipped = 0;
    for (int c = next_usable(m, own, t, -1); c < SLOTS; c = next_usable(m, own, t, c)) {
        if (*owner(own, c) == t + 1) { gap[n++] = (unsigned)skipped; skipped = 0; }
        else skipped++;
    }
    int best = 0, best_bits = INT_MAX;
    for (int k = 0; k <= K_MAX; k++) {
        int bits = 0;
        for (int i = 0; i < n; i++) bits += rice_bits(gap[i], k);
        if (bits < best_bits) { best = k; best_bits = bits; }
    }
    put(b, (unsigned)best, K_BITS);
    for (int i = 0; i < n; i++) put_rice(b, gap[i], best);
}

/* NULL, or why not */
static const char *get_type(Bits *b, const Map *m, Owners own, int t, int count)
{
    int k = (int)get(b, K_BITS), c = -1;
    for (int i = 0; i < count; i++) {
        unsigned skip = get_rice(b, k);
        c = next_usable(m, own, t, c);
        for (; skip && c < SLOTS; skip--) c = next_usable(m, own, t, c);
        if (c >= SLOTS) return "code has a tile off the map";
        *owner(own, c) = (uint8_t)(t + 1);
    }
    return NULL;
}

int army_encode(const Army *a, int mapid, char *out, size_t cap)
{
    if (mapid < 0 || mapid >= NUM_MAPS || army_validate(&(Rules){ mapid, NO_BUDGET }, a)) return 0;
    const Map *m = map_get(mapid);
    Owners own = { { 0 } };
    int count[U_TYPES] = { 0 };
    for (int i = 0; i < a->n; i++) {
        own[a->p[i].y][a->p[i].x] = (uint8_t)(a->p[i].type + 1);
        count[a->p[i].type]++;
    }
    Bits b = { 0 };
    put(&b, VERSION_SYM, CHAR_BITS);
    put(&b, (unsigned)mapid, MAP_BITS);
    for (int t = 0; t < U_TYPES; t++) put(&b, (unsigned)count[t], COUNT_BITS);
    for (int t = 0; t < U_TYPES; t++)
        if (count[t]) put_type(&b, m, own, t);

    int nc = (b.nbits + CHAR_BITS - 1) / CHAR_BITS;   /* padding bits are already 0 */
    if ((size_t)nc + 2 > cap) return 0;
    for (int i = 0; i < nc; i++) out[i] = CODE_ALPHABET[b.sym[i]];
    out[nc] = CODE_ALPHABET[checksum(b.sym, nc)];
    out[nc + 1] = 0;
    return nc + 1;
}

/* the army in canonical order, read off the owners grid */
static void army_of(Owners own, Army *a)
{
    a->n = 0;
    for (int y = 0; y < MAP_H; y++)
        for (int x = 0; x < HALF_W; x++)
            if (own[y][x]) a->p[a->n++] = (Placement){ (uint8_t)(own[y][x] - 1), (uint8_t)x, (uint8_t)y };
}

/* every rule but the budget, which army_import adds: the re-encode at the end
 * refuses any army that is not legal on its map */
static const char *army_decode(const char *s, int *mapid, Army *a)
{
    Bits b = { 0 };
    int nv = 0;
    for (; *s; s++) {
        int c = toupper((unsigned char)*s);
        if (isspace(c) || c == '-') continue;
        if (c == 'O') c = '0';
        if (c == 'I' || c == 'L') c = '1';
        const char *p = strchr(CODE_ALPHABET, c);
        if (!p) return "code contains an invalid character";
        if (nv >= MAX_CHARS) return "code too long";
        b.sym[nv++] = (uint8_t)(p - CODE_ALPHABET);
    }

    int nd = nv - 1;                      /* last symbol is the checksum */
    if (nd < 1) return "code too short";
    if (checksum(b.sym, nd) != b.sym[nd]) return "checksum mismatch - typo or truncated copy?";
    if (b.sym[0] < VERSION_SYM) return "code is from an older version of Shapewar";
    if (b.sym[0] > VERSION_SYM) return "code is from a newer version of Shapewar";
    b.nbits = nd * CHAR_BITS;
    b.pos = CHAR_BITS;

    int map = (int)get(&b, MAP_BITS), count[U_TYPES], total = 0;
    for (int t = 0; t < U_TYPES; t++) total += count[t] = (int)get(&b, COUNT_BITS);
    if (b.over) return "code too short";
    if (map >= NUM_MAPS) return "code is for an unknown map";
    if (total == 0) return "code has no units";
    if (total > MAX_PLACED) return "code has too many units";

    const Map *m = map_get(map);
    Owners own = { { 0 } };
    for (int t = 0; t < U_TYPES; t++) {
        if (!count[t]) continue;
        const char *err = get_type(&b, m, own, t, count[t]);
        if (err) return err;
    }
    if (b.over) return "code too short";
    army_of(own, a);

    /* any other k, padding or trailing symbols would give one army two codes */
    char back[CODE_BUF];
    if (army_encode(a, map, back, sizeof back) != nv) return "code is malformed";
    for (int i = 0; i < nd; i++)
        if (back[i] != CODE_ALPHABET[b.sym[i]]) return "code is malformed";
    *mapid = map;
    return NULL;
}

const char *army_import(const char *text, int budget, int *mapid, Army *a)
{
    const char *err = army_decode(text, mapid, a);
    if (err) return err;
    return army_validate(&(Rules){ *mapid, budget }, a);
}
