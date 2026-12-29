#ifndef RANDOM_H
#define RANDOM_H

#include <stdint.h>

#define RANDOM_MAX 0x7fff

// Returns the next number of the sequence, from 0 to RANDOM_MAX. The sequence is always the same, on every system: rand() of the C library
// isn't, and the initial RAM and the screens of the test runner depend on it
int Random_next(void);

// To repeat the sequence from a point
uint32_t Random_get_state(void);
void Random_set_state(uint32_t value);

#endif
