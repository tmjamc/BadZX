#ifndef TAPE_ACCEL_H
#define TAPE_ACCEL_H

#include <stdbool.h>

extern bool Tape_accel_active;

void Tape_accel_begin_frame(void);
void Tape_accel_step(void);

#endif
