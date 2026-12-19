#ifndef BEEPER_H
#define BEEPER_H

#include <stdint.h>

extern int16_t Beeper_sample;

void Beeper_init(void);
void Beeper_update_port(void);
void Beeper_update_sample(void);

#endif
