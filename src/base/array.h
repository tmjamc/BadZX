#ifndef ARRAY_H
#define ARRAY_H

#include <stddef.h>
#include <stdlib.h>
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ARRAY_FIRST_BYTES 4096

// Makes room for count items in an array that grows, NULL when it's empty, with its size in items in capacity. Returns the array, which can be
// another one, or NULL without memory: then the old one doesn't change, and it still has to be freed
static inline void* array_reserve(void* items, size_t* capacity, size_t count, size_t item_size)
{
    if (items != NULL && count <= *capacity)
    {
        return items;
    }

    size_t new_capacity = max(*capacity, max(ARRAY_FIRST_BYTES / item_size, 1));
    while (new_capacity < count)
    {
        new_capacity *= 2;
    }

    void* new_items = realloc(items, new_capacity * item_size);
    if (new_items != NULL)
    {
        *capacity = new_capacity;
    }
    return new_items;
}

#endif
