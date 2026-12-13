/*
 * armycode.h - army <-> short text code.
 *
 * Layout: one version symbol, map(4 bits), then per unit type its count
 * (5 bits each), then for every type that has units: k (3 bits) and one Rice
 * code per unit, padding to whole symbols, then one base32 checksum symbol.
 * A unit is sent as how many free tiles lie between it and the previous unit
 * of its type, walking the army's own half column by column (see armycode.c),
 * so a code says nothing about which side it will play. A code with another
 * version is refused with a message saying so (see CODE_VERSION in armycode.c).
 * A full column of 24 circles is 13 characters, 24 circles scattered at random
 * about 35. Alphabet is Crockford base32 (no I L O U); decoding is
 * case-insensitive and forgives O->0, I/L->1, spaces and dashes.
 * The budget is not in the code: the match decides it (army_import).
 */
#ifndef ARMYCODE_H
#define ARMYCODE_H
#include "world.h"
#include <stddef.h>

/* buffer size that holds the code of any legal army, NUL included */
#define CODE_BUF 80

extern const char CODE_ALPHABET[33];   /* the 32 symbols, in value order */

/* Encodes an army that is legal on map mapid at any budget, so each army has
 * exactly one code. Returns string length (>0), or 0 if the army is not legal
 * there or cap is too small. */
int army_encode(const Army *a, int mapid, char *out, size_t cap);

/* Decode AND validate: on success (NULL) *a is a legal army for map *mapid
 * within budget. Otherwise returns a human-readable reason and leaves *mapid,
 * *a undefined. */
const char *army_import(const char *text, int budget, int *mapid, Army *a);

#endif
