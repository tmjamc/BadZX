#ifndef U_GAME_CONTROLLER_H
#define U_GAME_CONTROLLER_H

#include <stdint.h>
#include <stdbool.h>
#include "hidapi.h"
#include "joystick.h"

#define GAME_CONTROLLER_MAX_DEVICES             16
#define GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE 64

typedef enum
{
    GAME_CONTROLLER_UNKNOWN,
    GAME_CONTROLLER_NINTENDO_PRO,
    GAME_CONTROLLER_DUALSHOCK4,
    GAME_CONTROLLER_DUALSENSE,
    GAME_CONTROLLER_DRAGONRISE
} Game_Controller_device_type;

typedef struct
{
    uint16_t vendor_id;
    uint16_t product_id;
    hid_device* device;
    char* path;
    hid_bus_type bus_type;
    int x_input_index;
    Game_Controller_device_type type;
    char description[GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE + 1];
    int idle_frame_count;
    bool lost; // It stopped answering: it is not read again until the list is updated
} Game_Controller_device;

typedef struct
{
    bool fire;
    bool left;
    bool right;
    bool up;
    bool down;
} Game_Controller_joystick_data;

extern Game_Controller_device Game_controller_devices[GAME_CONTROLLER_MAX_DEVICES];
extern int Game_controller_devices_count;
extern Game_Controller_joystick_data Game_controller_joystick_data[JOYSTICK_COUNT];

void Game_controller_init(void);
void Game_controller_clean_up(void);
void Game_controller_frame(void);
// Asks for a new list of the connected controllers, from any thread. A job builds it. With notify the changes are shown in a notification,
// and if no joystick is configured, a controller that has just been plugged in is bound. open_settings opens the joystick settings with it.
void Game_controller_update_devices(bool notify, bool open_settings);

#endif
