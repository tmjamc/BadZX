#include "game_controller.h"

#include <string.h>
#include <windows.h>
#include <Xinput.h>
#include <cfgmgr32.h>
#include "str.h"
#include "bytes.h"
#include "code_page.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_window_joystick_settings.h"
#include "ui_window_notification.h"
#include "ui_text.h"
#include "spectrum.h"
#include "jobs.h"
#include "platform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define STICK_THRESHOLD_12_BIT    0x300     // Switch Pro: 12 bit axes centred on 0x800
#define STICK_THRESHOLD_8_BIT     0x30      // DS4 / DualSense: 8 bit axes centred on 0x80
#define NOTIFICATION_MESSAGE_SIZE 300

// GUID_DEVINTERFACE_HID of hidclass.h
static const GUID HID_INTERFACE_GUID = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };

static HCMNOTIFICATION device_notification = NULL;

// What Game_controller_update_devices asks for
#define UPDATE_REQUESTED          0x01
#define UPDATE_NOTIFY             0x02
#define UPDATE_OPEN_SETTINGS      0x04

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

// A new list of controllers. A job builds it apart, and when it's finished the emulation thread replaces the current one with it
typedef struct
{
    Game_controller_Device devices[GAME_CONTROLLER_MAX_DEVICES];
    int count;
    int active_index[JOYSTICK_COUNT]; // The controller of each joystick, -1 without one
    Settings_Devices settings;        // A copy, as the current ones can change meanwhile
    bool bind_new;                    // If no joystick is configured, bind a new controller to joystick 1
    bool bound;                       // One was bound
    bool notify;
    bool open_settings;
} Update;

Game_controller_Device Game_controller_devices[GAME_CONTROLLER_MAX_DEVICES] = { 0 };
int Game_controller_devices_count = 0;

Game_controller_JoystickData Game_controller_joystick_data[JOYSTICK_COUNT];

static int active_device_index[JOYSTICK_COUNT] = { -1, -1 };

// Set by any thread, and cleared by the emulation thread when it starts the update
static Platform_Atomic update_request;

// One update at a time, so the current list doesn't change while a job compares the new one with it
static bool updating = false;

typedef DWORD(WINAPI* FnXInputGetCapabilitiesEx)(DWORD, DWORD, DWORD, XINPUT_CAPABILITIES_EX*);

static Game_controller_DeviceType identify_device(uint16_t vendor_id, uint16_t product_id)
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

static void get_xinput_devices(Update* update)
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
            for (int j = 0; j < update->count; j++)
            {
                if (update->devices[j].x_input_index != -1)
                {
                    continue;
                }

                if (caps.vendorId == update->devices[j].vendor_id && caps.productId == update->devices[j].product_id)
                {
                    update->devices[j].x_input_index = i;
                    break;
                }
            }
        }
    }

    FreeLibrary(hMod);
}

static void close_device(Game_controller_Device* dev)
{
    if (dev->device != NULL)
    {
        hid_close(dev->device);
    }

    free(dev->path);
}

static void close_devices(Game_controller_Device* devices, int count)
{
    for (int i = 0; i < count; i++)
    {
        close_device(&devices[i]);
    }
}

static void get_hidapi_devices(Update* update)
{
    struct hid_device_info* list = hid_enumerate(0, 0);

    for (struct hid_device_info* dev = list; dev && update->count < GAME_CONTROLLER_MAX_DEVICES; dev = dev->next)
    {
        if (dev->usage_page != 0x01 || (dev->usage != 0x04 && dev->usage != 0x05))
        {
            continue;
        }

        char* path = string_copy(dev->path);
        if (path == NULL)
        {
            break;
        }

        Game_controller_Device* d = &update->devices[update->count++];

        d->vendor_id = dev->vendor_id;
        d->product_id = dev->product_id;
        d->bus_type = dev->bus_type;
        d->x_input_index = -1;
        d->path = path;

        if (dev->product_string != NULL)
        {
            char* desc = Code_page_wide_to_utf8(dev->product_string);
            if (desc != NULL)
            {
                Code_page_copy_utf8(d->description, sizeof(d->description), desc);
                free(desc);
            }
        }

        d->type = identify_device(dev->vendor_id, dev->product_id);
    }

    hid_free_enumeration(list);
}

static void parse_hat(uint8_t hat, Game_controller_JoystickData* data)
{
    // hat switch: 0 = N, 1 = NE, 2 = E, 3 = SE, 4 = S, 5 = SW, 6 = W, 7 = NW

    data->left = (hat == 5 || hat == 6 || hat == 7);
    data->right = (hat == 1 || hat == 2 || hat == 3);
    data->up = (hat == 0 || hat == 1 || hat == 7);
    data->down = (hat == 3 || hat == 4 || hat == 5);
}

static void parse_joystick(uint8_t lx, uint8_t ly, uint8_t buttons0, Game_controller_JoystickData* data)
{
    // Common to DualShock 4, DualSense and DragonRise generic USB joystick:
    // lx, ly: 0x00..0xff, 0x80 centre, Y grows downwards
    // buttons0: bits 0-3 hat switch, bits 4-7 buttons

    parse_hat(buttons0 & 0x0f, data);
    data->fire = (buttons0 & 0xf0);
    data->left |= (lx < 0x80 - STICK_THRESHOLD_8_BIT);
    data->right |= (lx > 0x80 + STICK_THRESHOLD_8_BIT);
    data->up |= (ly < 0x80 - STICK_THRESHOLD_8_BIT);
    data->down |= (ly > 0x80 + STICK_THRESHOLD_8_BIT);
}

static void parse_dualshock4(const uint8_t* report, int count, Game_controller_JoystickData* data)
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

static void parse_dualsense(const uint8_t* report, int count, Game_controller_JoystickData* data)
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

static void parse_dragonrise(const uint8_t* report, int count, Game_controller_JoystickData* data)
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

static void parse_nintendo_pro(const uint8_t* report, int count, Game_controller_JoystickData* data)
{
    // Nintendo Switch Pro, standard input report 0x30

    if (count < 9 || report[0] != 0x30)
    {
        return;
    }

    int16_t lx = (report[6] | ((report[7] & 0x0f) << 8)) - 0x800;
    int16_t ly = (((report[7] >> 4) & 0x0f) | (report[8] << 4)) - 0x800;

    data->fire = (report[3] & 0x0f); // Y, X, B, A
    data->left = (lx < -STICK_THRESHOLD_12_BIT || (report[5] & 0x08));
    data->right = (lx > STICK_THRESHOLD_12_BIT  || (report[5] & 0x04));
    data->up = (ly > STICK_THRESHOLD_12_BIT || (report[5] & 0x02));
    data->down = (ly < -STICK_THRESHOLD_12_BIT || (report[5] & 0x01));
}

static void parse_xinput(const XINPUT_GAMEPAD* gamepad, Game_controller_JoystickData* data)
{
    data->fire = (gamepad->wButtons & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y));
    data->left = (gamepad->sThumbLX < -XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_LEFT));
    data->right = (gamepad->sThumbLX > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_RIGHT));
    data->up = (gamepad->sThumbLY > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_UP));
    data->down = (gamepad->sThumbLY < -XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE || (gamepad->wButtons & XINPUT_GAMEPAD_DPAD_DOWN));
}

static bool open_device(Game_controller_Device* dev)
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

// Binds the first controller that isn't in the current list to joystick 1 as a Kempston joystick
static bool bind_new_device(Update* update)
{
    for (int i = 0; i < update->count; i++)
    {
        const char* path = update->devices[i].path;

        bool is_new = true;
        for (int j = 0; j < Game_controller_devices_count && is_new; j++)
        {
            is_new = strcmp(Game_controller_devices[j].path, path) != 0;
        }

        if (is_new)
        {
            Settings_Joystick* joystick = &update->settings.joysticks[0];
            strncpy(joystick->path, path, SETTINGS_DEVICE_PATH_SIZE);
            joystick->path[SETTINGS_DEVICE_PATH_SIZE] = '\0';
            joystick->type = JOYSTICK_TYPE_KEMPSTON;
            return true;
        }
    }

    return false;
}

static bool has_joystick(const Settings_Devices* settings)
{
    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        if (settings->joysticks[i].type != JOYSTICK_TYPE_NONE)
        {
            return true;
        }
    }

    return false;
}

static bool is_joystick_device(const Settings_Joystick* joystick, const Game_controller_Device* dev)
{
    return joystick->type != JOYSTICK_TYPE_NONE && strncmp(dev->path, joystick->path, SETTINGS_DEVICE_PATH_SIZE) == 0;
}

// Opens the controllers of the joysticks. One that can't be opened is left out of the list
static void open_joystick_devices(Update* update)
{
    int count = 0;

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        update->active_index[i] = -1;
    }

    for (int i = 0; i < update->count; i++)
    {
        Game_controller_Device* dev = &update->devices[i];
        bool is_joystick[JOYSTICK_COUNT];
        bool is_used = false;
        for (int j = 0; j < JOYSTICK_COUNT; j++)
        {
            is_joystick[j] = is_joystick_device(&update->settings.joysticks[j], dev);
            is_used |= is_joystick[j];
        }

        if (is_used && !open_device(dev))
        {
            close_device(dev);
            continue;
        }

        for (int j = 0; j < JOYSTICK_COUNT; j++)
        {
            if (is_joystick[j])
            {
                update->active_index[j] = count;
            }
        }

        update->devices[count++] = *dev;
    }

    update->count = count;
}

static void update_work(void* data)
{
    Update* update = data;

    get_hidapi_devices(update);
    get_xinput_devices(update);

    if (update->bind_new && !has_joystick(&update->settings))
    {
        update->bound = bind_new_device(update);
    }

    open_joystick_devices(update);
}

// Called before the new list replaces the current one
static void notify_changes(const Update* update)
{
    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        const bool was_connected = active_device_index[i] != -1;
        const bool is_connected = update->active_index[i] != -1;

        if (was_connected != is_connected)
        {
            const Game_controller_Device* dev = is_connected ? &update->devices[update->active_index[i]] : &Game_controller_devices[active_device_index[i]];

            snprintf(notification_message, NOTIFICATION_MESSAGE_SIZE, UI_TEXT_ICON_JOYSTICK " Joystick %d %s." UI_TEXT_DETAIL "%s" UI_TEXT_FONT_SMALL "\n%s",
                i + 1, is_connected ? "Connected" : "Disconnected", dev->description, Joystick_interface_options[update->settings.joysticks[i].type]);
            UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, notification_message);
        }
    }
}

static void replace_devices(const Update* update)
{
    close_devices(Game_controller_devices, Game_controller_devices_count);

    memcpy(Game_controller_devices, update->devices, sizeof(Game_controller_devices));
    Game_controller_devices_count = update->count;

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        active_device_index[i] = update->active_index[i];
        Game_controller_joystick_data[i] = (Game_controller_JoystickData){ 0 };
    }

    // Unless the user has configured a joystick meanwhile
    if (update->bound && !has_joystick(&Settings_current.devices))
    {
        Settings_current.devices.joysticks[0] = update->settings.joysticks[0];
    }
}

static void update_done(void* data, bool completed)
{
    Update* update = data;

    updating = false;

    if (completed)
    {
        if (update->notify)
        {
            notify_changes(update);
        }

        replace_devices(update);

        if (update->open_settings)
        {
            UI_window_open(&UI_window_joystick_settings);
        }

        if (UI_window_find_index(&UI_window_joystick_settings) != -1)
        {
            UI_window_joystick_settings_refresh();
        }
    }
    else
    {
        // The application is closing: the new list is not used
        close_devices(update->devices, update->count);
    }

    free(update);
}

// Starts the update that was asked for, unless another one is running
static void start_update(void)
{
    if (updating || Platform_atomic_load(&update_request) == 0)
    {
        return;
    }

    Update* update = calloc(1, sizeof(Update));
    if (update == NULL)
    {
        return;
    }

    const long request = Platform_atomic_exchange(&update_request, 0);

    update->settings = Settings_current.devices;
    update->notify = (request & UPDATE_NOTIFY) != 0;
    update->open_settings = (request & UPDATE_OPEN_SETTINGS) != 0;
    update->bind_new = update->notify; // Only one that has just been plugged in

    updating = true;
    Jobs_run(update_work, update_done, update);
}

// Windows calls it from another thread when a controller is plugged in or out
static DWORD CALLBACK on_device_change(HCMNOTIFICATION notification, void* context, CM_NOTIFY_ACTION action, CM_NOTIFY_EVENT_DATA* data, DWORD size)
{
    (void)notification;
    (void)context;
    (void)data;
    (void)size;

    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL || action == CM_NOTIFY_ACTION_DEVICEINTERFACEREMOVAL)
    {
        Game_controller_update_devices(true, false);
    }

    return ERROR_SUCCESS;
}

static void register_device_notification(void)
{
    CM_NOTIFY_FILTER filter = { .cbSize = sizeof(filter), .FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE, .u.DeviceInterface.ClassGuid = HID_INTERFACE_GUID };

    if (CM_Register_Notification(&filter, NULL, on_device_change, &device_notification) != CR_SUCCESS)
    {
        device_notification = NULL;
    }
}

void Game_controller_init(void)
{
    // Before the other threads start. The first controller found is also a new one
    Update update = { .settings = Settings_current.devices, .bind_new = true };

    update_work(&update);
    replace_devices(&update);

    register_device_notification();
}

void Game_controller_clean_up(void)
{
    if (device_notification != NULL)
    {
        CM_Unregister_Notification(device_notification);
        device_notification = NULL;
    }

    close_devices(Game_controller_devices, Game_controller_devices_count);
    Game_controller_devices_count = 0;
}

void Game_controller_frame(void)
{
    start_update();

    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        Game_controller_Device* game_controller_device = active_device_index[i] != -1 ? &Game_controller_devices[active_device_index[i]] : NULL;
        Game_controller_JoystickData* game_controller_data = &(Game_controller_joystick_data[i]);

        // Without a controller the joystick is released, also the buttons that were held when it was disconnected
        if (game_controller_device == NULL || game_controller_device->lost)
        {
            Game_controller_joystick_data[i] = (Game_controller_JoystickData){ 0 };
            continue;
        }

        if (game_controller_device->x_input_index == -1)
        {
            // Read controller data through HIDAPI

            // Disable joystick disconnect timeout when throttling to avoid triggering repeatedly
            if (Spectrum_throttle)
            {
                game_controller_device->idle_frame_count = -1;
            }

            uint8_t report[96] = { 0 };
            int count = 0;

            // Drain the queue so we always end up with the newest state.
            while ((count = hid_read(game_controller_device->device, report, sizeof(report))) > 0)
            {
                Game_controller_joystick_data[i] = (Game_controller_JoystickData){ 0 };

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

            if (count == -1 || ++game_controller_device->idle_frame_count > 10)
            {
                // The device is disconnected. A HID controller only sends a report when something changes, so release its buttons
                Game_controller_joystick_data[i] = (Game_controller_JoystickData){ 0 };
                game_controller_device->lost = true;
                Game_controller_update_devices(true, false);
            }
        }
        else
        {
            // Read controller data through XInput

            Game_controller_joystick_data[i] = (Game_controller_JoystickData){ 0 };

            XINPUT_STATE state;
            memset(&state, 0, sizeof(state));

            DWORD result = XInputGetState(game_controller_device->x_input_index, &state);
            if (result != ERROR_SUCCESS)
            {
                // Device is disconnected
                game_controller_device->lost = true;
                Game_controller_update_devices(true, false);
                continue;
            }

            parse_xinput(&state.Gamepad, game_controller_data);
        }
    }

    Joystick_update();
}

bool Game_controller_poll(void)
{
    // The emulation thread reads them, in Game_controller_frame
    return false;
}

void Game_controller_update_devices(bool notify, bool open_settings)
{
    Platform_atomic_or(&update_request, UPDATE_REQUESTED | (notify ? UPDATE_NOTIFY : 0) | (open_settings ? UPDATE_OPEN_SETTINGS : 0));
}
