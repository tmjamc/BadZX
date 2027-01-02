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
// Returns false if the debugger stopped it in the middle of the frame: the next call goes on from there, with the rest of the frame
bool Spectrum_emulate_frame(void);
// The steps of the debugger (rewind.h): before each order, and back to where the last one was given
void Spectrum_save_step(void);
void Spectrum_step_back(void);
void Spectrum_forget_stopped_frame(void); // The machine is another one: the next call starts a frame
// Moves the RZX playback to the start of a frame of the recording (the last one at most), back or forward, without sound. It runs a few frames of
// the ULA in each call, so that the caller can go on with other things: returns true when it's there, or if the playback has ended
bool Spectrum_seek_rzx(uint32_t frame, int frames_max);
// Goes to a state of the rewind, or to the present (rewind.h), and draws it. Without sound, nor the keys that are pressed
void Spectrum_show_rewind(int index);
// Run-ahead, before and after each frame: that one is heard but not drawn, and the picture is the one that comes this many frames later with the
// keys pressed now. It does nothing with an RZX, the debugger or the throttle
void Spectrum_prepare_run_ahead(int frames);
void Spectrum_run_ahead(void);
// The Magic button of the Scorpion, which opens its monitor. It waits for an instruction outside the ROM, as the real one while it's held
bool Spectrum_has_magic_button(void);
void Spectrum_press_magic_button(void);
bool Spectrum_take_magic_button_missed(void); // True once if the program stayed in the ROM
void Spectrum_tact(void);
void Spectrum_set_throttle(bool throttle);
bool Spectrum_update_throttling(void);
int Spectrum_interrupt_signal_tacts_left(void); // The T-states left of the ULA's interrupt signal, 0 when it's not active

#endif
