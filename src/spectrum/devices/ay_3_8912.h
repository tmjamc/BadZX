#ifndef AY_3_8912_H
#define AY_3_8912_H

#include <stdint.h>

extern int16_t AY_channel_a_sample;
extern int16_t AY_channel_b_sample;
extern int16_t AY_channel_c_sample;

void AY_init(void);
void AY_tact(void);
void AY_select_register(int register_index);
void AY_set_register_value(uint8_t value);
uint8_t AY_get_register_value(void);
int AY_get_selected_register(void);

#endif
