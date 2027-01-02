#ifndef BEEPER_H
#define BEEPER_H

#include <stdint.h>

// The sample in progress
typedef struct
{
    int16_t sample;
    int64_t start_tact;
    int high_tacts;
} Beeper_State;

extern int16_t Beeper_sample;

void Beeper_init(void);
void Beeper_update_port(void);
void Beeper_update_sample(void);
void Beeper_get_state(Beeper_State* state);
void Beeper_set_state(const Beeper_State* state); // With the same clock

#endif
