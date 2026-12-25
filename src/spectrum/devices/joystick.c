#include "joystick.h"

#include "keyboard.h"
#include "game_controller.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

const char* Joystick_interface_options[JOYSTICK_TYPE_COUNT] =
{
    "(None)",
    "Kempston",
    "Sinclair",
    "Cursor / Protek",
    "Fuller"
};

bool Joystick_key_pressed[0x100] = { 0 };
uint8_t Joystick_kempston_data = 0x00;
uint8_t Joystick_fuller_data = 0xff;

// Keys pressed by each direction, in the order left, right, down, up, fire
static const char CURSOR_KEYS[] = "58670";
static const char SINCLAIR_KEYS[2][6] = { "67890", "12345" };

// A key is pressed if any joystick presses it
static void press_keys(const char* keys, const Game_Controller_joystick_data* joystick)
{
    Joystick_key_pressed[(uint8_t)keys[0]] |= joystick->left;
    Joystick_key_pressed[(uint8_t)keys[1]] |= joystick->right;
    Joystick_key_pressed[(uint8_t)keys[2]] |= joystick->down;
    Joystick_key_pressed[(uint8_t)keys[3]] |= joystick->up;
    Joystick_key_pressed[(uint8_t)keys[4]] |= joystick->fire;
}

static void apply_joystick(Joystick_Type type, const Game_Controller_joystick_data* joystick, const char* sinclair_keys)
{
    switch (type)
    {
        case JOYSTICK_TYPE_CURSOR:
            press_keys(CURSOR_KEYS, joystick);
            break;

        case JOYSTICK_TYPE_SINCLAIR:
            press_keys(sinclair_keys, joystick);
            break;

        case JOYSTICK_TYPE_KEMPSTON:
            if (joystick->fire)  Joystick_kempston_data |= 0x10;
            if (joystick->up)    Joystick_kempston_data |= 0x08;
            if (joystick->down)  Joystick_kempston_data |= 0x04;
            if (joystick->left)  Joystick_kempston_data |= 0x02;
            if (joystick->right) Joystick_kempston_data |= 0x01;
            break;

        case JOYSTICK_TYPE_FULLER:
            if (joystick->fire)  Joystick_fuller_data &= ~0x80;
            if (joystick->right) Joystick_fuller_data &= ~0x08;
            if (joystick->left)  Joystick_fuller_data &= ~0x04;
            if (joystick->down)  Joystick_fuller_data &= ~0x02;
            if (joystick->up)    Joystick_fuller_data &= ~0x01;
            break;

        default:
            break;
    }
}

void Joystick_update(void)
{
    // Clear all joystick data, the pressed keys will be mixed with an OR to avoid
    // sinclair/cursor types conflicts

    for (char c = '0'; c <= '9'; c++)
    {
        Joystick_key_pressed[c] = false;
    }

    Joystick_kempston_data = 0x00;
    Joystick_fuller_data = 0xff;

    apply_joystick(Settings_current.devices.joystick_1_type, &Game_controller_joystick_data[0], SINCLAIR_KEYS[0]);
    apply_joystick(Settings_current.devices.joystick_2_type, &Game_controller_joystick_data[1], SINCLAIR_KEYS[1]);

    Keyboard_update();
}
