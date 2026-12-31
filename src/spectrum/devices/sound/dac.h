#ifndef DAC_H
#define DAC_H

#include <stdint.h>
#include <stdbool.h>

// The interfaces that play samples: a digital to analogue converter of 8 bits (0 to 255, silence at 128) on a port. Settings_current.sound.dac tells which
// one is connected. They are only written: nothing answers when their port is read

extern int16_t DAC_sample;

void DAC_init(void);
bool DAC_is_port(uint16_t addr); // Of the connected one
void DAC_write(uint8_t data);

#endif
