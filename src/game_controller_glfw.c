#include "game_controller.h"

#include <stdio.h>
#include <string.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "code_page.h"
#include "platform.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_window_joystick_settings.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// Linux and macOS (game_controller.c on Windows). GLFW only allows to use the controllers from the main thread, so it reads them
// (Game_controller_poll) and leaves their list and their state for the emulation thread (Game_controller_frame)

#define STICK_THRESHOLD           0.375f // As the 8 bit axes on Windows
#define PATH_SIZE                 48     // The GUID of GLFW (32 characters) and a number
#define NOTIFICATION_MESSAGE_SIZE 300

// Position in the GUID of GLFW of the vendor and the product, 0079:0006
#define GUID_ID_OFFSET            8
#define GUID_ID_DRAGONRISE        "790000000600"

// Bits of the state of a controller
#define STATE_FIRE                0x01
#define STATE_LEFT                0x02
#define STATE_RIGHT               0x04
#define STATE_UP                  0x08
#define STATE_DOWN                0x10

// What Game_controller_update_devices asks for
#define UPDATE_REQUESTED          0x01
#define UPDATE_NOTIFY             0x02
#define UPDATE_OPEN_SETTINGS      0x04

typedef struct
{
    int id; // Of GLFW
    char path[PATH_SIZE];
    char description[GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE + 1];
} Controller;

typedef struct
{
    Controller controllers[GAME_CONTROLLER_MAX_DEVICES];
    int count;
} ControllerList;

Game_controller_Device Game_controller_devices[GAME_CONTROLLER_MAX_DEVICES] = { 0 };
int Game_controller_devices_count = 0;

Game_controller_JoystickData Game_controller_joystick_data[JOYSTICK_COUNT];

static char notification_message[NOTIFICATION_MESSAGE_SIZE + 1];

// Changed by the main thread, and copied by the emulation thread to its own list
static Platform_Lock connected_lock = PLATFORM_LOCK_INIT;
static ControllerList connected;

static ControllerList current;
static int active_index[JOYSTICK_COUNT] = { -1, -1 }; // The controller of each joystick in the current list, -1 without one

static Platform_Atomic states[GLFW_JOYSTICK_LAST + 1];
static Platform_Atomic update_request;

#pragma region Main thread
static bool is_dragonrise(int id)
{
    const char* guid = glfwGetJoystickGUID(id);
    return guid != NULL && strlen(guid) > GUID_ID_OFFSET && strncmp(guid + GUID_ID_OFFSET, GUID_ID_DRAGONRISE, strlen(GUID_ID_DRAGONRISE)) == 0;
}

static long get_stick_state(float x, float y)
{
    return (x < -STICK_THRESHOLD ? STATE_LEFT : 0) | (x > STICK_THRESHOLD ? STATE_RIGHT : 0) |
        (y < -STICK_THRESHOLD ? STATE_UP : 0) | (y > STICK_THRESHOLD ? STATE_DOWN : 0);
}

static long read_gamepad(const GLFWgamepadstate* gamepad)
{
    const unsigned char* buttons = gamepad->buttons;
    long state = get_stick_state(gamepad->axes[GLFW_GAMEPAD_AXIS_LEFT_X], gamepad->axes[GLFW_GAMEPAD_AXIS_LEFT_Y]);

    if (buttons[GLFW_GAMEPAD_BUTTON_A] || buttons[GLFW_GAMEPAD_BUTTON_B] || buttons[GLFW_GAMEPAD_BUTTON_X] || buttons[GLFW_GAMEPAD_BUTTON_Y])
    {
        state |= STATE_FIRE;
    }

    state |= buttons[GLFW_GAMEPAD_BUTTON_DPAD_LEFT] ? STATE_LEFT : 0;
    state |= buttons[GLFW_GAMEPAD_BUTTON_DPAD_RIGHT] ? STATE_RIGHT : 0;
    state |= buttons[GLFW_GAMEPAD_BUTTON_DPAD_UP] ? STATE_UP : 0;
    state |= buttons[GLFW_GAMEPAD_BUTTON_DPAD_DOWN] ? STATE_DOWN : 0;

    return state;
}

// A controller whose layout is unknown: the first stick and the first hat, and any button fires
static long read_joystick(int id)
{
    long state = 0;
    int count = 0;

    const float* axes = glfwGetJoystickAxes(id, &count);
    if (axes != NULL && count >= 2)
    {
        state |= get_stick_state(axes[0], axes[1]);
    }

    const unsigned char* hats = glfwGetJoystickHats(id, &count);
    const int hat_count = hats != NULL ? count : 0;
    if (hat_count > 0)
    {
        state |= (hats[0] & GLFW_HAT_LEFT) ? STATE_LEFT : 0;
        state |= (hats[0] & GLFW_HAT_RIGHT) ? STATE_RIGHT : 0;
        state |= (hats[0] & GLFW_HAT_UP) ? STATE_UP : 0;
        state |= (hats[0] & GLFW_HAT_DOWN) ? STATE_DOWN : 0;
    }

    // GLFW adds four buttons for each hat after the real ones
    const unsigned char* buttons = glfwGetJoystickButtons(id, &count);
    for (int i = 0; buttons != NULL && i < count - hat_count * 4; i++)
    {
        state |= buttons[i] ? STATE_FIRE : 0;
    }

    return state;
}

static long read_controller(int id)
{
    // The arcade encoders of DragonRise have buttons that the layout of a gamepad leaves out
    GLFWgamepadstate gamepad;
    if (!is_dragonrise(id) && glfwGetGamepadState(id, &gamepad))
    {
        return read_gamepad(&gamepad);
    }

    return read_joystick(id);
}

// Other devices with axes, as the motion sensors of a controller, are also joysticks for GLFW
static bool is_controller(int id)
{
    int axis_count = 0;
    int hat_count = 0;
    int button_count = 0;
    glfwGetJoystickAxes(id, &axis_count);
    glfwGetJoystickHats(id, &hat_count);
    glfwGetJoystickButtons(id, &button_count);

    return glfwJoystickIsGamepad(id) || ((axis_count >= 2 || hat_count > 0) && button_count > hat_count * 4);
}

static int find_path(const ControllerList* list, const char* path)
{
    for (int i = 0; i < list->count; i++)
    {
        if (strcmp(list->controllers[i].path, path) == 0)
        {
            return i;
        }
    }

    return -1;
}

static void add_controller(int id)
{
    const char* guid = glfwGetJoystickGUID(id);
    const char* name = glfwGetJoystickName(id);
    if (guid == NULL || name == NULL || !is_controller(id))
    {
        return;
    }

    Platform_lock(&connected_lock);

    if (connected.count < GAME_CONTROLLER_MAX_DEVICES)
    {
        Controller* controller = &connected.controllers[connected.count];
        controller->id = id;
        Code_page_copy_utf8(controller->description, sizeof(controller->description), name);

        // Two controllers of the same model have the same GUID
        int number = 1;
        do
        {
            snprintf(controller->path, PATH_SIZE, "%s#%d", guid, number++);
        }
        while (find_path(&connected, controller->path) != -1);

        connected.count++;
    }

    Platform_unlock(&connected_lock);
}

static void remove_controller(int id)
{
    Platform_lock(&connected_lock);

    for (int i = 0; i < connected.count; i++)
    {
        if (connected.controllers[i].id == id)
        {
            connected.count--;
            memmove(&connected.controllers[i], &connected.controllers[i + 1], (size_t)(connected.count - i) * sizeof(Controller));
            break;
        }
    }

    Platform_unlock(&connected_lock);
}

static void on_joystick(int id, int event)
{
    if (event == GLFW_CONNECTED)
    {
        add_controller(id);
    }
    else
    {
        remove_controller(id);
    }

    Game_controller_update_devices(true, false);
}

bool Game_controller_poll(void)
{
    // Reading a controller can remove it from the list, if it was unplugged
    int ids[GAME_CONTROLLER_MAX_DEVICES];
    const int count = connected.count;
    for (int i = 0; i < count; i++)
    {
        ids[i] = connected.controllers[i].id;
    }

    for (int i = 0; i < count; i++)
    {
        Platform_atomic_store(&states[ids[i]], read_controller(ids[i]));
    }

    return connected.count > 0;
}
#pragma endregion

#pragma region Emulation thread
static bool has_joystick(void)
{
    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        if (Settings_current.devices.joysticks[i].type != JOYSTICK_TYPE_NONE)
        {
            return true;
        }
    }

    return false;
}

// Binds the first controller that isn't in the previous list to joystick 1 as a Kempston joystick
static void bind_new_controller(const ControllerList* previous)
{
    for (int i = 0; i < current.count; i++)
    {
        const char* path = current.controllers[i].path;
        if (find_path(previous, path) == -1)
        {
            Settings_Joystick* joystick = &Settings_current.devices.joysticks[0];
            snprintf(joystick->path, sizeof(joystick->path), "%s", path);
            joystick->type = JOYSTICK_TYPE_KEMPSTON;
            return;
        }
    }
}

static void notify_change(int joystick, bool is_connected, const char* description)
{
    snprintf(notification_message, NOTIFICATION_MESSAGE_SIZE, UI_TEXT_ICON_JOYSTICK " Joystick %d %s." UI_TEXT_DETAIL "%s" UI_TEXT_FONT_SMALL "\n%s",
        joystick + 1, is_connected ? "Connected" : "Disconnected", description, Joystick_interface_options[Settings_current.devices.joysticks[joystick].type]);
    UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, notification_message);
}

static void update_list(bool bind_new, bool notify)
{
    const ControllerList previous = current;

    Platform_lock(&connected_lock);
    current = connected;
    Platform_unlock(&connected_lock);

    for (int i = 0; i < current.count; i++)
    {
        Game_controller_Device* device = &Game_controller_devices[i];
        device->path = current.controllers[i].path;
        memcpy(device->description, current.controllers[i].description, sizeof(device->description));
    }
    Game_controller_devices_count = current.count;

    if (bind_new && !has_joystick())
    {
        bind_new_controller(&previous);
    }

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const Settings_Joystick* joystick = &Settings_current.devices.joysticks[i];
        const int previous_index = active_index[i];
        active_index[i] = joystick->type != JOYSTICK_TYPE_NONE ? find_path(&current, joystick->path) : -1;

        const bool is_connected = active_index[i] != -1;
        if (notify && is_connected != (previous_index != -1))
        {
            notify_change(i, is_connected, is_connected ? current.controllers[active_index[i]].description : previous.controllers[previous_index].description);
        }
    }
}

static void process_update_request(void)
{
    const long request = Platform_atomic_exchange(&update_request, 0);
    if (request == 0)
    {
        return;
    }

    const bool notify = (request & UPDATE_NOTIFY) != 0;
    update_list(notify, notify);

    if (request & UPDATE_OPEN_SETTINGS)
    {
        UI_window_open(&UI_window_joystick_settings);
    }

    if (UI_window_find_index(&UI_window_joystick_settings) != -1)
    {
        UI_window_joystick_settings_refresh();
    }
}

void Game_controller_frame(void)
{
    process_update_request();

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const long state = active_index[i] != -1 ? Platform_atomic_load(&states[current.controllers[active_index[i]].id]) : 0;

        Game_controller_joystick_data[i] = (Game_controller_JoystickData)
        {
            .fire = (state & STATE_FIRE) != 0,
            .left = (state & STATE_LEFT) != 0,
            .right = (state & STATE_RIGHT) != 0,
            .up = (state & STATE_UP) != 0,
            .down = (state & STATE_DOWN) != 0
        };
    }

    Joystick_update();
}
#pragma endregion

void Game_controller_init(void)
{
    glfwSetJoystickCallback(on_joystick);

    for (int id = 0; id <= GLFW_JOYSTICK_LAST; id++)
    {
        if (glfwJoystickPresent(id))
        {
            add_controller(id);
        }
    }

    // Before the other threads start. The first controller found is also a new one
    update_list(true, false);
}

void Game_controller_clean_up(void)
{
    glfwSetJoystickCallback(NULL);
}

void Game_controller_update_devices(bool notify, bool open_settings)
{
    Platform_atomic_or(&update_request, UPDATE_REQUESTED | (notify ? UPDATE_NOTIFY : 0) | (open_settings ? UPDATE_OPEN_SETTINGS : 0));
}
