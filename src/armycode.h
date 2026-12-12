/*
 * armycode.h - army <-> short text code.
 *
 * Layout (bits):  version(2) map(4) count(5) { type(2) cell(9) } * count,
 * pad to 5, then one base32 checksum character. A code with another version
 * is refused with a message saying so (see CODE_VERSION in armycode.c).
 * cell = y * HALF_W + x in the army's own frame (see world.h), so a code says
 * nothing about which side it will play.
 * 11 bits per unit: a typical 15-unit army is ~37 characters, the 24-circle
 * maximum is 56. Alphabet is Crockford base32 (no I L O U); decoding is
 * case-insensitive and forgives O->0, I/L->1, spaces and dashes.
 */
#ifndef ARMYCODE_H
#define ARMYCODE_H
#include "world.h"
#include <stddef.h>

/* buffer size that holds the code of any legal army, NUL included */
#define CODE_BUF 80

extern const char CODE_ALPHABET[33];   /* the 32 symbols, in value order */

/* Encodes any army whose fields fit the layout (type, own-half tile, count),
 * in the order given; it does NOT check the game rules (canonical order
 * included): that is army_validate's job, and the lobby only ever holds valid
 * armies. Returns string length (>0), or 0 if a field doesn't fit or cap is
 * too small. */
int army_encode(const Army *a, int mapid, char *out, size_t cap);

/* Decode AND validate: on success (NULL) *a is a legal army for map *mapid.
 * Otherwise returns a human-readable reason and leaves *mapid, *a undefined. */
const char *army_import(const char *text, int *mapid, Army *a);

#endif
