#include "random.h"

#include <stdint.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The generator of rand() in the C library of Microsoft, started with its default seed
#define MULTIPLIER 214013u
#define INCREMENT  2531011u

static uint32_t state = 1;

int Random_next(void)
{
    state = state * MULTIPLIER + INCREMENT;
    return (int)((state >> 16) & RANDOM_MAX);
}
