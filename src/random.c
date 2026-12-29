#include "random.h"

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

uint32_t Random_get_state(void)
{
    return state;
}

void Random_set_state(uint32_t value)
{
    state = value;
}
