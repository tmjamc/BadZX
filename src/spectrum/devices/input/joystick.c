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
static const char SINCLAIR_KEYS[JOYSTICK_COUNT][6] = { "67890", "12345" };

// Frames that the fire button is pressed, and then released: 5, 8 and 12 shots per second
static const int AUTOFIRE_FRAMES[SETTINGS_AUTOFIRE_COUNT] = { 0, 5, 3, 2 };

static int fire_held_frames[JOYSTICK_COUNT];

// A key is pressed if any joystick presses it
static void press_keys(const char* keys, const Game_ControllerJoystickData* joystick)
{
    Joystick_key_pressed[(uint8_t)keys[0]] |= joystick->left;
    Joystick_key_pressed[(uint8_t)keys[1]] |= joystick->right;
    Joystick_key_pressed[(uint8_t)keys[2]] |= joystick->down;
    Joystick_key_pressed[(uint8_t)keys[3]] |= joystick->up;
    Joystick_key_pressed[(uint8_t)keys[4]] |= joystick->fire;
}

// The first shot goes out at once, whenever the button is pressed
static bool apply_autofire(int joystick, bool fire)
{
    const int frames = AUTOFIRE_FRAMES[Settings_current.devices.autofire];

    if (!fire || frames == 0)
    {
        fire_held_frames[joystick] = 0;
        return fire;
    }

    const bool pressed = fire_held_frames[joystick] < frames;
    fire_held_frames[joystick] = (fire_held_frames[joystick] + 1) % (frames * 2);
    return pressed;
}

static void apply_joystick(Joystick_Type type, const Game_ControllerJoystickData* joystick, const char* sinclair_keys)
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

    for (int c = '0'; c <= '9'; c++)
    {
        Joystick_key_pressed[c] = false;
    }

    Joystick_kempston_data = 0x00;
    Joystick_fuller_data = 0xff;

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        Game_ControllerJoystickData joystick = Game_controller_joystick_data[i];
        joystick.fire = apply_autofire(i, joystick.fire);
        apply_joystick(Settings_current.devices.joysticks[i].type, &joystick, SINCLAIR_KEYS[i]);
    }

    Keyboard_update();
}
