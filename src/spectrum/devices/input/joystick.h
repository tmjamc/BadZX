#ifndef JOYSTICK_H
#define JOYSTICK_H

#include <stdbool.h>
#include <stdint.h>

#define JOYSTICK_COUNT 2

typedef enum
{
    JOYSTICK_TYPE_NONE,
    JOYSTICK_TYPE_KEMPSTON,
    JOYSTICK_TYPE_SINCLAIR,
    JOYSTICK_TYPE_CURSOR,
    JOYSTICK_TYPE_FULLER,
    JOYSTICK_TYPE_COUNT
} Joystick_Type;

extern const char* Joystick_interface_options[JOYSTICK_TYPE_COUNT];
extern bool Joystick_key_pressed[0x100];
extern uint8_t Joystick_kempston_data;
extern uint8_t Joystick_fuller_data;

// Once per frame, as it counts the ones of the autofire
void Joystick_update(void);

#endif
