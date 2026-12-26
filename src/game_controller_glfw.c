#include "game_controller.h"

#include "ui_window.h"
#include "ui_main.h"
#include "ui_window_joystick_settings.h"
#include "joystick.h"

// Linux and macOS (game_controller.c on Windows). The controllers aren't read yet

Game_controller_Device Game_controller_devices[GAME_CONTROLLER_MAX_DEVICES] = { 0 };
int Game_controller_devices_count = 0;

Game_controller_JoystickData Game_controller_joystick_data[JOYSTICK_COUNT];

void Game_controller_init(void)
{
}

void Game_controller_clean_up(void)
{
}

void Game_controller_frame(void)
{
    Joystick_update();
}

void Game_controller_update_devices(bool notify, bool open_settings)
{
    (void)notify;

    if (open_settings)
    {
        UI_window_open(&UI_window_joystick_settings);
    }
}
