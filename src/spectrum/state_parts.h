#ifndef STATE_PARTS_H
#define STATE_PARTS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The static variables of a module, listed once to copy them together, to a buffer and back
typedef struct
{
    void* data;
    size_t size;
} State_Part;

#define STATE_PART(variable) { &(variable), sizeof(variable) }

static inline size_t State_parts_size(const State_Part* parts, int count)
{
    size_t size = 0;
    for (int i = 0; i < count; i++)
    {
        size += parts[i].size;
    }
    return size;
}

static inline void State_parts_get(const State_Part* parts, int count, uint8_t* buffer)
{
    for (int i = 0; i < count; i++)
    {
        memcpy(buffer, parts[i].data, parts[i].size);
        buffer += parts[i].size;
    }
}

static inline void State_parts_set(const State_Part* parts, int count, const uint8_t* buffer)
{
    for (int i = 0; i < count; i++)
    {
        memcpy(parts[i].data, buffer, parts[i].size);
        buffer += parts[i].size;
    }
}

#endif
