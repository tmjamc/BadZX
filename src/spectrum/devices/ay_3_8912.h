#ifndef AY_3_8912_H
#define AY_3_8912_H

#include <stdint.h>

// With Settings_current.sound.turbosound there are two chips (TurboSound), and the program chooses the one that the ports use. The samples are the sum of both

extern int16_t AY_channel_a_sample;
extern int16_t AY_channel_b_sample;
extern int16_t AY_channel_c_sample;

void AY_init(void);
void AY_tact(void);
void AY_select_register(int register_index);
void AY_set_register_value(uint8_t value);
uint8_t AY_get_register_value(void);
uint8_t AY_get_first_chip(uint8_t* values); // Its 16 registers, for the snapshots. Returns the selected one

#endif
