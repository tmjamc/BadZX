#ifndef JOYSTICK_H
#define JOYSTICK_H

#include <stdbool.h>
#include <stdint.h>

#define JOYSTICK_OPTIONS_COUNT 5

typedef enum
{
    JOYSTICK_TYPE_NONE,
    JOYSTICK_TYPE_KEMPSTON,
    JOYSTICK_TYPE_SINCLAIR,
    JOYSTICK_TYPE_CURSOR,
    JOYSTICK_TYPE_FULLER
} Joystick_Type;

extern const char* Joystick_interface_options[JOYSTICK_OPTIONS_COUNT];
extern bool Joystick_key_pressed[0x100];
extern uint8_t Joystick_kempston_data;
extern uint8_t Joystick_fuller_data;

void Joystick_update(void);

#endif
