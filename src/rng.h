/*
 * rng.h - a tiny deterministic random number generator (32-bit LCG, returns
 * the top 24 bits). Not part of the game rules: it only makes random armies,
 * and its state is whatever the caller seeds it with.
 */
#ifndef RNG_H
#define RNG_H
#include <stdint.h>

static inline uint32_t rng_next(uint32_t *state)
{
    *state = *state * 1664525u + 1013904223u;
    return *state >> 8;
}

#endif
