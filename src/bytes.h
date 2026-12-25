#ifndef BYTES_H
#define BYTES_H

#include <stdint.h>

static inline uint16_t bytes_read16(const uint8_t* p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static inline uint32_t bytes_read24(const uint8_t* p)
{
    return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16);
}

static inline uint32_t bytes_read32(const uint8_t* p)
{
    return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void bytes_write16(uint8_t* p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static inline void bytes_write32(uint8_t* p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

#endif
