#include "game_controller.h"

#include <string.h>
#include <windows.h>
#include <Xinput.h>
#include "str.h"
#include "bytes.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_window_joystick_settings.h"
#include "ui_window_notification.h"
#include "ui_text.h"
#include "spectrum.h"
#include "jobs.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define STICK_TRESHOLD_12_BIT     0x300     // Switch Pro: 12 bit axes centred on 0x800
#define STICK_TRESHOLD_8_BIT      0x30      // DS4 / DualSense: 8 bit axes centred on 0x80
#define NOTIFICATION_MESSAGE_SIZE 300

static char notification_message[NOTIFICATION_MESSAGE_SIZE + 1];

typedef struct
{
    XINPUT_CAPABILITIES Capabilities;
    WORD vendorId;
    WORD productId;
    WORD revisionId;
    WORD unk1;
    DWORD unk2;
} XINPUT_CAPABILITIES_EX;

typedef struct
{
    char prev_device_1_description[GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE + 1];
    char prev_device_2_description[GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE + 1];
    int prev_device_1_index;
    int prev_device_2_index;
    const char* prev_interface_1;
    const char* prev_interface_2;
    bool notify;
    bool open_settings;
} Devices;

Game_Controller_device Game_controller_devices[GAME_CONTROLLER_MAX_DEVICES] = {0};
int Game_controller_devices_count = 0;

Game_Controller_joystick_data Game_controller_joystick_data[2];

static int active_device_index[2] = { -1, -1 };

typedef DWORD(WINAPI* FnXInputGetCapabilitiesEx)(DWORD, DWORD, DWORD, XINPUT_CAPABILITIES_EX*);

static Game_Controller_device_type identify_device(uint16_t vendor_id, uint16_t product_id)
{
    switch (((uint32_t)vendor_id << 16) | product_id)
    {
        // Nintendo Switch Pro controller
        case 0x057e2009:
            return GAME_CONTROLLER_NINTENDO_PRO;

        // Sony DualShock 4 (v1, v2, USB wireless adapter)
        case 0x054c05c4:
        case 0x054c09cc:
        case 0x054c0ba0:
            return GAME_CONTROLLER_DUALSHOCK4;

        // Sony DualSense, DualSense Edge
        case 0x054c0ce6:
        case 0x054c0df2:
            return GAME_CONTROLLER_DUALSENSE;

        // DragonRise "Generic USB Joystick" (Zero Delay arcade encoders, cheap gamepads)
        case 0x00790006:
            return GAME_CONTROLLER_DRAGONRISE;

        // No decoder or decoded through XInput
        default:
            return GAME_CONTROLLER_UNKNOWN;
    }
}

static void get_xinput_devices(void)
{
    HMODULE hMod = LoadLibraryW(L"xinput1_4.dll");
    if (!hMod)
    {
        return;
    }

    FnXInputGetCapabilitiesEx XInputGetCapabilitiesEx = (FnXInputGetCapabilitiesEx)GetProcAddress(hMod, (LPCSTR)108);
    if (!XInputGetCapabilitiesEx)
    {
        FreeLibrary(hMod);
        return;
    }

    for (DWORD i = 0; i < 4; ++i)
    {
        XINPUT_CAPABILITIES_EX caps;
        memset(&caps, 0, sizeof caps);

        if (XInputGetCapabilitiesEx(1, i, 0, &caps) == ERROR_SUCCESS)
        {
            for (int j = 0; j < Game_controller_devices_count; j++)
            {
                if (Game_controller_devices[j].x_input_index != -1)
                {
                    continue;
                }

                if (caps.vendorId == Game_controller_devices[j].vendor_id && caps.productId == Game_controller_devices[j].product_id)
                {
                    Game_controller_devices[j].x_input_index = i;
                    break;
                }
            }
        }
    }

    FreeLibrary(hMod);
}

static void close_all_devices(void)
{
    for (int i = 0; i < GAME_CONTROLLER_MAX_DEVICES; i++)
    {
        if (Game_controller_devices[i].device != NULL)
        {
            hid_close(Game_controller_devices[i].device);
        }

        free(Game_controller_devices[i].path);
    }

    memset(Game_controller_devices, 0, sizeof(Game_controller_devices));
    Game_controller_devices_count = 0;
}

static void get_hidapi_devices(void)
{
    int i = 0;

    struct hid_device_info* list = hid_enumerate(0, 0);

    for (struct hid_device_info* dev = list; dev && i < GAME_CONTROLLER_MAX_DEVICES; dev = dev->next)
    {
        if (dev->usage_page != 0x01 || (dev->usage != 0x04 && dev->usage != 0x05))
        {
            continue;
        }

        Game_Controller_device* d = &Game_controller_devices[i];

        d->vendor_id = dev->vendor_id;
        d->product_id = dev->product_id;
        d->bus_type = dev->bus_type;
        d->x_input_index = -1;
        d->path = _strdup(dev->path);

        if (dev->product_string != NULL)
        {
            char* desc = string_wchar_to_cp1252(dev->product_string);
            if (desc != NULL)
            {
                strncpy(d->description, desc, GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE);
                d->description[GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE] = '\0';
                free(desc);
            }
        }

        d->type = identify_device(dev->vendor_id, dev->product_id);

        i++;
    }

    hid_free_enumeration(list);

    Game_controller_devices_count = i;
}

static void parse_hat(uint8_t hat, Game_Controller_joystick_data* data)
{
    // hat switch: 0 = N, 1 = NE, 2 = E, 3 = SE, 4 = S, 5 = SW, 6 = W, 7 = NW

    data->left = (hat == 5 || hat == 6 || hat == 7);
    data->right = (hat == 1 || hat == 2 || hat == 3);
    data->up = (hat == 0 || hat == 1 || hat == 7);
    data->down = (hat == 3 || hat == 4 || hat == 5);
}

static void parse_joystick(uint8_t lx, uint8_t ly, uint8_t buttons0, Game_Controller_joystick_data* data)
{
    // Common to DualShock 4, DualSense and DragonRise generic USB joystick:
    // lx, ly: 0x00..0xff, 0x80 centre, Y grows downwards
    // buttons0: bits 0-3 hat switch, bits 4-7 buttons

    parse_hat(buttons0 & 0x0f, data);
    data->fire = (buttons0 & 0xf0);
    data->left |= (lx < 0x80 - STICK_TRESHOLD_8_BIT);
    data->right |= (lx > 0x80 + STICK_TRESHOLD_8_BIT);
    data->up |= (ly < 0x80 - STICK_TRESHOLD_8_BIT);
    data->down |= (ly > 0x80 + STICK_TRESHOLD_8_BIT);
}

static void parse_dualshock4(const uint8_t* report, int count, Game_Controller_joystick_data* data)
{
    // DualShock 4. Layouts (report[0] is the report id, as returned by hid_read):
    // 0x01, 64 bytes (USB) or 10 bytes (Bluetooth "simple" mode, before the host reads feature report 0x02):
    // [1] lx [2] ly [3] rx [4] ry [5] hat+face buttons [6] shoulders/share/options/L3/R3 [7] PS/touchpad/counter
    // [8] L2 analog [9] R2 analog
    // 0x11 (Bluetooth full mode): same fields as 0x01 but shifted by two header bytes -> [3] lx ... [7] buttons0

    const uint8_t* d;

    if (report[0] == 0x01 && count >= 10)
    {
        d = report + 1;
    }
    else if (report[0] == 0x11 && count >= 14)
    {
        d = report + 3;
    }
    else
    {
        return;
    }

    parse_joystick(d[0], d[1], d[4], data);
}

static void parse_dualsense(const uint8_t* report, int count, Game_Controller_joystick_data* data)
{
    // DualSense. Layouts:
    // 0x01, 64 bytes (USB), or 10 bytes (Bluetooth simple mode, identical to the DS4 one):
    // [1] lx [2] ly [3] rx [4] ry [5] L2 [6] R2 [7] seq [8] hat+face buttons [9] buttons1 [10] buttons2 ...
    // 0x31 (Bluetooth full mode): [1] sequence, then the same block starting at [2] lx ... [7] L2 analog [9] buttons0
    // Note: over Bluetooth the controller sends the short 0x01 report until the host reads feature report 0x05
    // (calibration data), after which it switches to 0x31. This code handles both.

    if (report[0] == 0x01 && count >= 64)           // USB
    {
        parse_joystick(report[1], report[2], report[8], data);
    }
    else if (report[0] == 0x01 && count >= 10)      // Bluetooth, simple report (DS4 layout)
    {
        parse_joystick(report[1], report[2], report[5], data);
    }
    else if (report[0] == 0x31 && count >= 12)      // Bluetooth, full report
    {
        parse_joystick(report[2], report[3], report[9], data);
    }
}

static void parse_dragonrise(const uint8_t* report, int count, Game_Controller_joystick_data* data)
{
    // DragonRise generic USB joystick (0079:0006). No report id, 8 bytes, from its HID report descriptor:
    // [0] X  [1] Y   8 bit, 0x00 / ~0x7f / 0xff for arcade sticks
    // [2] Z  [3] Z (duplicate usage)  [4] Rz   (unused here)
    // [5] bits 0-3: hat switch (0-7, anything else = released); bits 4-7: buttons 1-4
    // [6] buttons 5-12 (1 bit each)
    // [7] vendor defined byte (ignored)
    // The hat/face-button nibbles are laid out like the Sony ones, so sony_to_kempston() can be reused.

    if (count < 7)
    {
        return;
    }

    parse_joystick(report[0], report[1], report[5], data);
    data->fire |= report[6];
}

static void parse_nintendo_pro(const uint8_t* report, int count, Game_Controller_joystick_data* data)
{
    // Nintendo Switch Pro, standard input report 0x30

    if (count < 9 || report[0] != 0x30)
    {
        return;
    }

    int16_t lx = (report[6] | ((report[7] & 0x0f) << 8)) - 0x800;
    int16_t ly = (((report[7] >> 4) & 0x0f) | (report[8] << 4)) - 0x800;

    data->fire = (report[3] & 0x0f); // Y, X, B, A
    data->left = (lx < -STICK_TRESHOLD_12_BIT || (report[5] & 0x08));
    data->right = (lx > STICK_TRESHOLD_12_BIT  || (report[5] & 0x04));
    data->up = (ly > STICK_TRESHOLD_12_BIT || (report[5] & 0x02));
    data->down = (ly < -STICK_TRESHOLD_12_BIT || (report[5] & 0x01));
}

static void parse_xinput(const XINPUT_GAMEPAD* gamepad, Game_Controller_joystick_data* data)
{
    data->fire = (gamepad->wButtons & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y));
    data->left = (gamepad->sThumbLX < -XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_LEFT));
    data->right = (gamepad->sThumbLX > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_RIGHT));
    data->up = (gamepad->sThumbLY > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_UP));
    data->down = (gamepad->sThumbLY < -XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_DOWN));
}

static bool open_device(Game_Controller_device* dev)
{
    dev->device = hid_open_path(dev->path);
    if (dev->device == NULL)
    {
        return false;
    }

    if (hid_set_nonblocking(dev->device, 1) != 0)
    {
        return false;
    }

    if (dev->type == GAME_CONTROLLER_NINTENDO_PRO)
    {
        // Handshake if the controller is connected via USB
        if (dev->bus_type == HID_API_BUS_USB)
        {
            uint8_t cmd[] = { 0x80, 0x02 };
            if (hid_write(dev->device, cmd, 2) == -1)
            {
                return false;
            }

            uint8_t read[40];
            if (hid_read(dev->device, read, 40) == -1)
            {
                return false;
            }

            cmd[1] = 0x04;
            if (hid_write(dev->device, cmd, 2) == -1)
            {
                return false;
            }
        }

        // Set input report to 0x30
        uint8_t cmd[] =
        {
            0x01,
            0x00,

            0x00,0x01,0x40,0x40,
            0x00,0x01,0x40,0x40,

            0x03,
            0x30
        };

        if (hid_write(dev->device, cmd, sizeof(cmd)) == -1)
        {
            return false;
        }
    }
    else if (dev->type == GAME_CONTROLLER_DUALSENSE && dev->bus_type == HID_API_BUS_BLUETOOTH)
    {
        // Reading feature report 0x05 (calibration) is what makes a Bluetooth DualSense switch from the
        // short 0x01 report to the full 0x31 report. Optional: parse_dualsense() copes with both.
        uint8_t feature[41] = { 0x05 };
        if (hid_get_feature_report(dev->device, feature, sizeof(feature)) == -1)
        {
            return false;
        }
    }
    else if (dev->type == GAME_CONTROLLER_DUALSHOCK4 && dev->bus_type == HID_API_BUS_BLUETOOTH)
    {
        // Same idea for a Bluetooth DualShock 4: feature report 0x02 (calibration) enables report 0x11.
        uint8_t feature[37] = { 0x02 };
        if (hid_get_feature_report(dev->device, feature, sizeof(feature)) == -1)
        {
            return false;
        }
    }

    return true;
}

static void update_done(void* data, bool completed)
{
    Devices* devices = data;

    if (completed)
    {
        if (devices->open_settings)
        {
            UI_window_open(&UI_window_joystick_settings);
        }

        if (UI_window_find_index(&UI_window_joystick_settings) != -1)
        {
            UI_window_joystick_settings_refresh();
        }

        if (devices->notify)
        {
            if (devices->prev_device_1_index != -1 && active_device_index[0] == -1 && devices->prev_device_1_description[0])
            {
                snprintf(notification_message, NOTIFICATION_MESSAGE_SIZE, UI_TEXT_ICON_JOYSTICK " Joystick 1 Disconnected." UI_TEXT_DETAIL "%s" UI_TEXT_FONT_SMALL "\n%s", devices->prev_device_1_description, devices->prev_interface_1);
                UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, notification_message);
            }

            if (devices->prev_device_2_index != -1 && active_device_index[1] == -1 && devices->prev_device_2_description[0])
            {
                snprintf(notification_message, NOTIFICATION_MESSAGE_SIZE, UI_TEXT_ICON_JOYSTICK " Joystick 2 Disconnected." UI_TEXT_DETAIL "%s" UI_TEXT_FONT_SMALL "\n%s", devices->prev_device_2_description, devices->prev_interface_2);
                UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, notification_message);
            }

            if (devices->prev_device_1_index == -1 && active_device_index[0] != -1)
            {
                snprintf(notification_message, NOTIFICATION_MESSAGE_SIZE, UI_TEXT_ICON_JOYSTICK " Joystick 1 Connected." UI_TEXT_DETAIL "%s" UI_TEXT_FONT_SMALL "\n%s", Game_controller_devices[active_device_index[0]].description, Joystick_interface_options[Settings_current.devices.joystick_1_type]);
                UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, notification_message);
            }

            if (devices->prev_device_2_index == -1 && active_device_index[1] != -1)
            {
                snprintf(notification_message, NOTIFICATION_MESSAGE_SIZE, UI_TEXT_ICON_JOYSTICK " Joystick 2 Connected." UI_TEXT_DETAIL "%s" UI_TEXT_FONT_SMALL "\n%s", Game_controller_devices[active_device_index[1]].description, Joystick_interface_options[Settings_current.devices.joystick_2_type]);
                UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, notification_message);
            }
        }
    }

    free(devices);
}

static void remove_device(int index)
{
    Game_controller_devices_count--;

    for (int i = index; i < Game_controller_devices_count; i++)
    {
        Game_controller_devices[i] = Game_controller_devices[i + 1];
    }
}

// Binds the first controller that wasn't in the previous list to joystick 1 as a Kempston joystick.
static void bind_new_device(char** old_paths, int old_count)
{
    for (int i = 0; i < Game_controller_devices_count; i++)
    {
        const char* path = Game_controller_devices[i].path;
        if (path == NULL)
        {
            continue;
        }

        bool is_new = true;
        for (int j = 0; j < old_count; j++)
        {
            if (old_paths[j] != NULL && strcmp(old_paths[j], path) == 0)
            {
                is_new = false;
                break;
            }
        }

        if (is_new)
        {
            strncpy(Settings_current.devices.joystick_1_path, path, SETTINGS_DEVICE_PATH_SIZE);
            Settings_current.devices.joystick_1_path[SETTINGS_DEVICE_PATH_SIZE] = '\0';
            Settings_current.devices.joystick_1_type = JOYSTICK_TYPE_KEMPSTON;
            return;
        }
    }
}

static void update_work(void* data)
{
    Devices* devices = data;

    active_device_index[0] = -1;
    active_device_index[1] = -1;

    // With no joystick configured, a controller gets a default binding: the first one found at startup (devices is NULL),
    // or one that has just been plugged in.
    bool bind_default = (devices == NULL || devices->notify) && Settings_current.devices.joystick_1_type == JOYSTICK_TYPE_NONE &&
                        Settings_current.devices.joystick_2_type == JOYSTICK_TYPE_NONE;

    char* old_paths[GAME_CONTROLLER_MAX_DEVICES];
    int old_count = 0;
    if (bind_default)
    {
        for (int i = 0; i < Game_controller_devices_count; i++)
        {
            old_paths[old_count++] = Game_controller_devices[i].path != NULL ? _strdup(Game_controller_devices[i].path) : NULL;
        }
    }

    close_all_devices();
    get_hidapi_devices();
    get_xinput_devices();

    if (bind_default)
    {
        bind_new_device(old_paths, old_count);

        for (int i = 0; i < old_count; i++)
        {
            free(old_paths[i]);
        }
    }

    for (int i = 0; i < Game_controller_devices_count; i++)
    {
        if (Settings_current.devices.joystick_1_type != JOYSTICK_TYPE_NONE && strncmp(Game_controller_devices[i].path, Settings_current.devices.joystick_1_path, SETTINGS_DEVICE_PATH_SIZE) == 0)
        {
            if (open_device(&Game_controller_devices[i]))
            {
                active_device_index[0] = i;
            }
            else
            {
                remove_device(i);
            }
        }
        if (Settings_current.devices.joystick_2_type != JOYSTICK_TYPE_NONE && strncmp(Game_controller_devices[i].path, Settings_current.devices.joystick_2_path, SETTINGS_DEVICE_PATH_SIZE) == 0)
        {
            if (open_device(&Game_controller_devices[i]))
            {
                active_device_index[1] = i;
            }
            else
            {
                remove_device(i);
            }
        }
    }
}

void Game_controller_init(void)
{
    update_work(NULL);
}

void Game_controller_clean_up(void)
{
    close_all_devices();
}

void Game_controller_frame(void)
{
    for (int i = 0; i < 2; i++)
    {
        // Without a controller the joystick is released, also the buttons that were held when it was disconnected
        if (active_device_index[i] < 0 || active_device_index[i] >= Game_controller_devices_count)
        {
            Game_controller_joystick_data[i] = (Game_Controller_joystick_data){ 0 };
            continue;
        }

        Game_Controller_device* game_controller_device = &(Game_controller_devices[active_device_index[i]]);
        Game_Controller_joystick_data* game_controller_data = &(Game_controller_joystick_data[i]);

        if (game_controller_device->x_input_index == -1)
        {
            // Read controller data through HIDAPI

            if (game_controller_device->device == NULL)
            {
                Game_controller_joystick_data[i] = (Game_Controller_joystick_data){ 0 };
                continue;
            }

            // Disable joystick disconnect timeout when throttling to avoid triggering repeatedly
            if (Spectrum_throttle)
            {
                game_controller_device->idle_frame_count = -1;
            }

            uint8_t report[96] = {0};
            int count = 0;

            // Drain the queue so we always end up with the newest state.
            while ((count = hid_read(game_controller_device->device, report, sizeof(report))) > 0)
            {
                Game_controller_joystick_data[i] = (Game_Controller_joystick_data){ 0 };

                game_controller_device->idle_frame_count = -1;

                switch (game_controller_device->type)
                {
                    case GAME_CONTROLLER_NINTENDO_PRO:
                        parse_nintendo_pro(report, count, game_controller_data);
                        break;

                    case GAME_CONTROLLER_DUALSHOCK4:
                        parse_dualshock4(report, count, game_controller_data);
                        break;

                    case GAME_CONTROLLER_DUALSENSE:
                        parse_dualsense(report, count, game_controller_data);
                        break;

                    case GAME_CONTROLLER_DRAGONRISE:
                        parse_dragonrise(report, count, game_controller_data);
                        break;

                    default:
                        break;
                }   
            }

            if (count == -1)
            {
                // The device is disconnected. A HID controller only sends a report when something changes, so release its buttons
                Game_controller_joystick_data[i] = (Game_Controller_joystick_data){ 0 };
            }

            if (count == -1 || ++game_controller_device->idle_frame_count > 10)
            {
                // Device is disconnected
                Game_controller_update_devices(true, false);
            }
        }
        else
        {
            // Read controller data through XInput

            Game_controller_joystick_data[i] = (Game_Controller_joystick_data){ 0 };

            XINPUT_STATE state;
            memset(&state, 0, sizeof(state));

            DWORD result = XInputGetState(game_controller_device->x_input_index, &state);
            if (result != ERROR_SUCCESS)
            {
                // Device is disconnected
                Game_controller_update_devices(true, false);
                continue;
            }

            parse_xinput(&state.Gamepad, game_controller_data);
        }
    }

    Joystick_update();
}

void Game_controller_update_devices(bool notify, bool open_settings)
{
    Devices* devices = calloc(1, sizeof(Devices));

    devices->notify = notify;
    devices->open_settings = open_settings;

    devices->prev_device_1_index = active_device_index[0];
    devices->prev_device_2_index = active_device_index[1];

    devices->prev_device_1_description[0] = '\0';
    devices->prev_device_2_description[0] = '\0';
    if (devices->prev_device_1_index >= 0 && devices->prev_device_1_index < Game_controller_devices_count)
    {
        strncpy(devices->prev_device_1_description, Game_controller_devices[devices->prev_device_1_index].description, GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE);
    }
    if (devices->prev_device_2_index >= 0 && devices->prev_device_2_index < Game_controller_devices_count)
    {
        strncpy(devices->prev_device_2_description, Game_controller_devices[devices->prev_device_2_index].description, GAME_CONTROLLER_DEVICE_DESCRIPTION_SIZE);
    }

    devices->prev_interface_1 = Joystick_interface_options[Settings_current.devices.joystick_1_type];
    devices->prev_interface_2 = Joystick_interface_options[Settings_current.devices.joystick_2_type];

    Jobs_run(update_work, update_done, devices);
}
