#ifndef SPECTRUM_H
#define SPECTRUM_H

#include <stdint.h>
#include <stdbool.h>

#define SPECTRUM_DEVICE_TACT_MASK 0x0f     // The devices run once every 16 T-states (Spectrum_tact)

extern bool Spectrum_throttle;

void Spectrum_init(void);
void Spectrum_clean_up(void);
void Spectrum_reset(void);
bool Spectrum_is_loading_with_rom(void);
void Spectrum_emulate_frame(void);
// Moves the RZX playback to the start of a frame of the recording (the last one at most), back or forward, without sound. It runs a few frames of
// the ULA in each call, so that the caller can go on with other things: returns true when it's there, or if the playback has ended
bool Spectrum_seek_rzx(uint32_t frame, int frames_max);
void Spectrum_tact(void);
void Spectrum_set_throttle(bool throttle);
bool Spectrum_update_throttling(void);
int Spectrum_interrupt_signal_tacts_left(void); // The T-states left of the ULA's interrupt signal, 0 when it's not active

#endif
