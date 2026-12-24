#ifndef SPECTRUM_H
#define SPECTRUM_H

#include <stdbool.h>

#define SPECTRUM_DEVICE_TACT_MASK 0x0f     // The devices run once every 16 T-states (Spectrum_tact)

extern bool Spectrum_throttle;

void Spectrum_init(void);
void Spectrum_clean_up(void);
void Spectrum_reset(void);
void Spectrum_emulate_frame(void);
void Spectrum_tact(void);
void Spectrum_set_throttle(bool throttle);
bool Spectrum_update_throttling(void);

#endif
