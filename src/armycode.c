#include "armycode.h"
#include <ctype.h>
#include <string.h>

const char CODE_ALPHABET[33] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* field widths of the layout described in armycode.h */
enum { VERSION_BITS = 2, MAP_BITS = 4, COUNT_BITS = 5, TYPE_BITS = 2, CELL_BITS = 9, CHAR_BITS = 5 };
enum { HDR_BITS = VERSION_BITS + MAP_BITS + COUNT_BITS, UNIT_BITS = TYPE_BITS + CELL_BITS };

/* Bump on any change to the layout or to how a fight plays out, so a code from
 * another build is refused by name instead of misread or fought differently.
 * 0 is taken: codes from before this field start with the top bits of the map
 * id, which are 0. 1: line of sight did not yet follow the arrow's path. */
#define CODE_VERSION 2
#define MAX_CHARS 128   /* longest accepted input, checksum included */

_Static_assert(CODE_VERSION > 0 && CODE_VERSION < 1 << VERSION_BITS, "CODE_VERSION does not fit VERSION_BITS");
_Static_assert(NUM_MAPS <= 1 << MAP_BITS,          "map id does not fit MAP_BITS");
_Static_assert(MAX_PLACED < 1 << COUNT_BITS,       "unit count does not fit COUNT_BITS");
_Static_assert(U_TYPES <= 1 << TYPE_BITS,          "unit type does not fit TYPE_BITS");
_Static_assert(MAP_H * HALF_W <= 1 << CELL_BITS,   "half-map cell does not fit CELL_BITS");
enum { MAX_DATA_CHARS = (HDR_BITS + UNIT_BITS * MAX_PLACED + CHAR_BITS - 1) / CHAR_BITS };
_Static_assert(MAX_DATA_CHARS + 2 <= CODE_BUF,       "largest code does not fit CODE_BUF");
_Static_assert(MAX_DATA_CHARS < MAX_CHARS,           "largest code does not fit MAX_CHARS");

/* A bit stream stored directly as base32 symbols (CHAR_BITS bits each). */
typedef struct { uint8_t sym[MAX_CHARS]; int nbits; } Bits;

static void put(Bits *b, unsigned v, int n)
{
    while (n--) {
        int i = b->nbits++;
        if ((v >> n) & 1) b->sym[i / CHAR_BITS] |= (uint8_t)(1 << (CHAR_BITS - 1 - i % CHAR_BITS));
    }
}
static unsigned get(const Bits *b, int *pos, int n)
{
    unsigned v = 0;
    while (n--) {
        int i = (*pos)++;
        v = (v << 1) | ((b->sym[i / CHAR_BITS] >> (CHAR_BITS - 1 - i % CHAR_BITS)) & 1);
    }
    return v;
}
/* odd weights: any single-character typo changes the sum */
static unsigned checksum(const uint8_t *sym, int n)
{
    unsigned sum = 0;
    for (int i = 0; i < n; i++) sum += sym[i] * (unsigned)(2 * i + 1);
    return sum & 31;
}

int army_encode(const Army *a, int mapid, char *out, size_t cap)
{
    /* representability only, see armycode.h */
    if (a->n < 0 || a->n > MAX_PLACED || mapid < 0 || mapid >= NUM_MAPS) return 0;
    Bits b = { {0}, 0 };
    put(&b, CODE_VERSION, VERSION_BITS);
    put(&b, (unsigned)mapid, MAP_BITS);
    put(&b, (unsigned)a->n, COUNT_BITS);
    for (int i = 0; i < a->n; i++) {
        const Placement *p = &a->p[i];
        if (p->type >= U_TYPES || p->x >= HALF_W || p->y >= MAP_H) return 0;
        put(&b, p->type, TYPE_BITS);
        put(&b, (unsigned)place_cell(*p), CELL_BITS);
    }
    int nc = (b.nbits + CHAR_BITS - 1) / CHAR_BITS;   /* padding bits are already 0 */
    if ((size_t)nc + 2 > cap) return 0;
    for (int i = 0; i < nc; i++) out[i] = CODE_ALPHABET[b.sym[i]];
    out[nc] = CODE_ALPHABET[checksum(b.sym, nc)];
    out[nc + 1] = 0;
    return nc + 1;
}

/* structure only; army_import adds the game rules */
static const char *army_decode(const char *s, int *mapid, Army *a)
{
    Bits b = { {0}, 0 };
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
    if (nd * CHAR_BITS < HDR_BITS) return "code too short";
    if (checksum(b.sym, nd) != b.sym[nd]) return "checksum mismatch - typo or truncated copy?";
    b.nbits = nd * CHAR_BITS;

    int pos = 0;
    int version = (int)get(&b, &pos, VERSION_BITS);
    if (version < CODE_VERSION) return "code is from an older version of Shapewar";
    if (version > CODE_VERSION) return "code is from a newer version of Shapewar";
    int map = (int)get(&b, &pos, MAP_BITS);
    int n   = (int)get(&b, &pos, COUNT_BITS);
    if (n > MAX_PLACED) return "code has too many units";
    int pad = b.nbits - (HDR_BITS + UNIT_BITS * n);
    if (pad < 0 || pad >= CHAR_BITS) return "code has the wrong length";
    if (map >= NUM_MAPS) return "code is for an unknown map";

    memset(a, 0, sizeof *a);
    a->n = n;
    for (int i = 0; i < n; i++) {
        unsigned type = get(&b, &pos, TYPE_BITS), cell = get(&b, &pos, CELL_BITS);
        if (type >= U_TYPES) return "code has an unknown unit type";
        if (cell >= MAP_H * HALF_W) return "code has a tile off the map";
        a->p[i].type = (uint8_t)type;
        a->p[i].x = (uint8_t)(cell % HALF_W);
        a->p[i].y = (uint8_t)(cell / HALF_W);
    }
    if (get(&b, &pos, pad)) return "code has junk padding";
    *mapid = map;
    return NULL;
}

const char *army_import(const char *text, int *mapid, Army *a)
{
    const char *err = army_decode(text, mapid, a);
    if (err) return err;
    return army_validate(map_get(*mapid), a);
}
