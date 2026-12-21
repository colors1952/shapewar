/*
 * armycode.h - army <-> short text code.
 *
 * Layout: one version symbol, then the army arithmetic-coded as base-32 digits,
 * then one checksum symbol. The likelier an army, the shorter its code: lines,
 * blocks and halves that mirror each other cost little (see code_units in
 * armycode.c). A full column of 24 circles is 7 characters, a multiplayer
 * army scattered at random about 22. A code says nothing about which side it
 * will play. A code with another version is refused with a message saying so
 * (see CODE_VERSION in armycode.c). Alphabet is Crockford base32 (no I L O U);
 * decoding is case-insensitive and forgives O->0, I/L->1, spaces and dashes.
 * The budget is not in the code: the match decides it (army_import).
 */
#ifndef ARMYCODE_H
#define ARMYCODE_H
#include "world.h"
#include <stddef.h>

/* buffer size for a code, NUL included. The longest code found by searching for
 * the worst legal army is about 80 characters. */
#define CODE_BUF 128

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
