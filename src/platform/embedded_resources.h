#ifndef EMBEDDED_RESOURCES_H
#define EMBEDDED_RESOURCES_H

#include <stddef.h>
#include <stdint.h>

// The files of resources.rc as C arrays, for the systems without resources in the executable. cmake/embed_resources.cmake writes them when building

typedef struct
{
    int id;
    const char* type;
    const uint8_t* data;
    size_t size;
} Embedded_Resource;

extern const Embedded_Resource Embedded_resources[];
extern const size_t Embedded_resources_count;

#endif
