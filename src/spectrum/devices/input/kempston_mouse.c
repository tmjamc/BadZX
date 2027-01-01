#include "kempston_mouse.h"

#include <limits.h>
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// Only A8 and A10 choose the register. With A8 = 0 and A10 = 1 (0xfedf) it isn't the mouse
#define PORT_MASK         0x05ff
#define PORT_BUTTONS      0x00df // 0xfadf
#define PORT_X            0x01df // 0xfbdf
#define PORT_Y            0x05df // 0xffdf

// A pressed button is a 0. Bit 3 is always 1, and the high bits count the steps of the wheel
#define BUTTON_BIT_RIGHT  0x01
#define BUTTON_BIT_LEFT   0x02
#define BUTTON_BIT_MIDDLE 0x04
#define BUTTONS_RELEASED  0x0f

// The programs take the difference between two reads as a signed byte, so a larger movement would go the other way
#define FRAME_MOVE_MAX    100.0f
#define PRESS_FRAMES_MIN  3 // A very short click lasts this, or a program that doesn't read the buttons in each frame would miss it

typedef struct
{
    bool held;
    int frames_left;
} Button;

static const uint8_t BUTTON_BITS[KEMPSTON_MOUSE_BUTTON_COUNT] = { BUTTON_BIT_LEFT, BUTTON_BIT_RIGHT, BUTTON_BIT_MIDDLE };

// The counters don't start equal nor at the value of an empty port, as some programs look at them to know if there is a mouse
static uint8_t x = 0x80;
static uint8_t y = 0x60;
static uint8_t wheel = 0x0f;
static Button buttons[KEMPSTON_MOUSE_BUTTON_COUNT];
static float pending_x = 0.0f; // Not applied yet, with the fractions left
static float pending_y = 0.0f;
static int pending_wheel = 0;
static int frames_since_read = INT_MAX;

bool Kempston_mouse_is_port(uint16_t addr)
{
    switch (addr & PORT_MASK)
    {
        case PORT_BUTTONS:
        case PORT_X:
        case PORT_Y:
            return true;
    }

    return false;
}

uint8_t Kempston_mouse_read(uint16_t addr)
{
    frames_since_read = 0;

    switch (addr & PORT_MASK)
    {
        case PORT_X:
            return x;

        case PORT_Y:
            return y;
    }

    uint8_t data = (uint8_t)(wheel << 4 | BUTTONS_RELEASED);
    for (int i = 0; i < KEMPSTON_MOUSE_BUTTON_COUNT; i++)
    {
        if (buttons[i].held || buttons[i].frames_left > 0)
        {
            data &= (uint8_t)~BUTTON_BITS[i];
        }
    }

    return data;
}

// Returns the whole pixels and leaves the fraction for the next frame
static int take_movement(float* pending)
{
    const float movement = min(max(*pending, -FRAME_MOVE_MAX), FRAME_MOVE_MAX);
    const int pixels = (int)movement;
    *pending = movement - (float)pixels;
    return pixels;
}

void Kempston_mouse_frame(void)
{
    x = (uint8_t)(x + take_movement(&pending_x));
    y = (uint8_t)(y - take_movement(&pending_y)); // It grows upwards

    const int steps = pending_wheel / KEMPSTON_MOUSE_WHEEL_STEP;
    pending_wheel -= steps * KEMPSTON_MOUSE_WHEEL_STEP;
    wheel = (uint8_t)((wheel + steps) & 0x0f);

    for (int i = 0; i < KEMPSTON_MOUSE_BUTTON_COUNT; i++)
    {
        if (buttons[i].frames_left > 0)
        {
            buttons[i].frames_left--;
        }
    }

    if (frames_since_read < INT_MAX)
    {
        frames_since_read++;
    }
}

void Kempston_mouse_move(float delta_x, float delta_y)
{
    pending_x += delta_x;
    pending_y += delta_y;
}

void Kempston_mouse_set_button(Kempston_Mouse_Button button, bool pressed)
{
    buttons[button].held = pressed;
    if (pressed)
    {
        buttons[button].frames_left = PRESS_FRAMES_MIN + 1; // The next frame takes one before it's emulated
    }
}

void Kempston_mouse_release_buttons(void)
{
    for (int i = 0; i < KEMPSTON_MOUSE_BUTTON_COUNT; i++)
    {
        buttons[i].held = false;
    }
}

void Kempston_mouse_turn_wheel(int delta)
{
    pending_wheel += delta;
}

bool Kempston_mouse_was_read(int frames)
{
    return frames_since_read <= frames;
}
