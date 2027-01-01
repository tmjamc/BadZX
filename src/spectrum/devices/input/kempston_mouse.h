#ifndef KEMPSTON_MOUSE_H
#define KEMPSTON_MOUSE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    KEMPSTON_MOUSE_BUTTON_LEFT,
    KEMPSTON_MOUSE_BUTTON_RIGHT,
    KEMPSTON_MOUSE_BUTTON_MIDDLE,
    KEMPSTON_MOUSE_BUTTON_COUNT
} Kempston_Mouse_Button;

#define KEMPSTON_MOUSE_WHEEL_STEP 120 // The units of a step of the wheel

bool Kempston_mouse_is_port(uint16_t addr);
uint8_t Kempston_mouse_read(uint16_t addr);
void Kempston_mouse_frame(void); // Before each emulated frame: it applies what has moved since the last one
void Kempston_mouse_move(float delta_x, float delta_y); // In pixels of the Spectrum, downwards
void Kempston_mouse_set_button(Kempston_Mouse_Button button, bool pressed);
void Kempston_mouse_release_buttons(void);
void Kempston_mouse_turn_wheel(int delta); // In units of the wheel, positive upwards
bool Kempston_mouse_was_read(int frames); // Whether the program has read it in the last frames

#endif
