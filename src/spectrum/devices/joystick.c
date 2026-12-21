#include "joystick.h"

#include "keyboard.h"
#include "game_controller.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

const char* Joystick_interface_options[JOYSTICK_OPTIONS_COUNT] =
{
    "(None)",
    "Kempston",
    "Sinclair",
    "Cursor / Protek",
    "Fuller"
};

bool Joystick_key_pressed[0x100] = {0};
uint8_t Joystick_kempston_data = 0x00;
uint8_t Joystick_fuller_data = 0xff;

void Joystick_update(void)
{
    for (char c = '0'; c <= '9'; c++)
    {
        Joystick_key_pressed[c] = false;
    }

    Joystick_kempston_data = 0x00;
    Joystick_fuller_data = 0xff;

    if (Settings_current.devices.joystick_1_type == JOYSTICK_TYPE_CURSOR)
    {
        Joystick_key_pressed['5'] = Game_controller_joystick_data[0].left;
        Joystick_key_pressed['6'] = Game_controller_joystick_data[0].down;
        Joystick_key_pressed['7'] = Game_controller_joystick_data[0].up;
        Joystick_key_pressed['8'] = Game_controller_joystick_data[0].right;
        Joystick_key_pressed['0'] = Game_controller_joystick_data[0].fire;
    }

    if (Settings_current.devices.joystick_2_type == JOYSTICK_TYPE_CURSOR)
    {
        Joystick_key_pressed['5'] = Game_controller_joystick_data[1].left;
        Joystick_key_pressed['6'] = Game_controller_joystick_data[1].down;
        Joystick_key_pressed['7'] = Game_controller_joystick_data[1].up;
        Joystick_key_pressed['8'] = Game_controller_joystick_data[1].right;
        Joystick_key_pressed['0'] = Game_controller_joystick_data[1].fire;
    }

    if (Settings_current.devices.joystick_1_type == JOYSTICK_TYPE_SINCLAIR)
    {
        Joystick_key_pressed['6'] = Game_controller_joystick_data[0].left;
        Joystick_key_pressed['7'] = Game_controller_joystick_data[0].right;
        Joystick_key_pressed['8'] = Game_controller_joystick_data[0].down;
        Joystick_key_pressed['9'] = Game_controller_joystick_data[0].up;
        Joystick_key_pressed['0'] = Game_controller_joystick_data[0].fire;
    }

    if (Settings_current.devices.joystick_2_type == JOYSTICK_TYPE_SINCLAIR)
    {
        Joystick_key_pressed['1'] = Game_controller_joystick_data[1].left;
        Joystick_key_pressed['2'] = Game_controller_joystick_data[1].right;
        Joystick_key_pressed['3'] = Game_controller_joystick_data[1].down;
        Joystick_key_pressed['4'] = Game_controller_joystick_data[1].up;
        Joystick_key_pressed['5'] = Game_controller_joystick_data[1].fire;
    }

    if (Settings_current.devices.joystick_1_type == JOYSTICK_TYPE_KEMPSTON)
    {
        if (Game_controller_joystick_data[0].fire)  Joystick_kempston_data |= 0x10;
        if (Game_controller_joystick_data[0].up)    Joystick_kempston_data |= 0x08;
        if (Game_controller_joystick_data[0].down)  Joystick_kempston_data |= 0x04;
        if (Game_controller_joystick_data[0].left)  Joystick_kempston_data |= 0x02;
        if (Game_controller_joystick_data[0].right) Joystick_kempston_data |= 0x01;
    }

    if (Settings_current.devices.joystick_2_type == JOYSTICK_TYPE_KEMPSTON)
    {
        if (Game_controller_joystick_data[1].fire)  Joystick_kempston_data |= 0x10;
        if (Game_controller_joystick_data[1].up)    Joystick_kempston_data |= 0x08;
        if (Game_controller_joystick_data[1].down)  Joystick_kempston_data |= 0x04;
        if (Game_controller_joystick_data[1].left)  Joystick_kempston_data |= 0x02;
        if (Game_controller_joystick_data[1].right) Joystick_kempston_data |= 0x01;
    }

    if (Settings_current.devices.joystick_1_type == JOYSTICK_TYPE_FULLER)
    {
        if (Game_controller_joystick_data[0].fire)  Joystick_fuller_data &= ~0x80;
        if (Game_controller_joystick_data[0].right) Joystick_fuller_data &= ~0x08;
        if (Game_controller_joystick_data[0].left)  Joystick_fuller_data &= ~0x04;
        if (Game_controller_joystick_data[0].down)  Joystick_fuller_data &= ~0x02;
        if (Game_controller_joystick_data[0].up)    Joystick_fuller_data &= ~0x01;
    }

    if (Settings_current.devices.joystick_2_type == JOYSTICK_TYPE_FULLER)
    {
        if (Game_controller_joystick_data[1].fire)  Joystick_fuller_data &= ~0x80;
        if (Game_controller_joystick_data[1].right) Joystick_fuller_data &= ~0x08;
        if (Game_controller_joystick_data[1].left)  Joystick_fuller_data &= ~0x04;
        if (Game_controller_joystick_data[1].down)  Joystick_fuller_data &= ~0x02;
        if (Game_controller_joystick_data[1].up)    Joystick_fuller_data &= ~0x01;
    }

    Keyboard_update();
}
