#ifndef IO_H
#define IO_H

#include <stdint.h>

uint8_t IO_read(uint16_t addr);
void IO_write(uint16_t addr, uint8_t data);

#endif
