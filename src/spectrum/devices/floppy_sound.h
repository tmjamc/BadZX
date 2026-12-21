#ifndef FLOPPY_SOUND_H
#define FLOPPY_SOUND_H

#include <stdint.h>

void Floppy_sound_init(void);
void Floppy_sound_step(void);
void Floppy_sound_mix(int16_t* samples, int frame_count);

#endif
