#include "win_app.h"

#include <string.h>
#include <windowsx.h>
#include <Dbt.h>
#include "settings.h"
#include "paths.h"
#include "main.h"
#include "display.h"
#include "ui_main.h"
#include "game_controller.h"
#include "audio.h"
#include "pgo_train.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WM_UI_DETACH_CHANGE (WM_USER + 0x0001)

HINSTANCE WinApp_instance;
HWND WinApp_main_window;
HWND WinApp_ui_window;
bool WinApp_cursor_outside_client = false;

static const char* const MAIN_WINDOW_CLASS_NAME = "MainWindowClass";
static const char* const MAIN_WINDOW_TITLE = "BadZX";
static const char* const UI_WINDOW_CLASS_NAME = "UiWindowClass";
static const char* const UI_WINDOW_TITLE = "BadZX";

static HCURSOR cursor_arrow;
static HCURSOR cursor_none;
static bool mouse_tracking = false;

static HDEVNOTIFY device_notify = NULL;

static void clean_up(void)
{
    if (WinApp_main_window != NULL)
    {
        DestroyWindow(WinApp_main_window);
    }

    if (WinApp_instance != NULL)
    {
        UnregisterClass(MAIN_WINDOW_CLASS_NAME, WinApp_instance);
        UnregisterClass(UI_WINDOW_CLASS_NAME, WinApp_instance);
    }
}

static void leave_client_window(void)
{
    SetCursor(cursor_arrow);
    WinApp_cursor_outside_client = true;
    UI_process_input_mouse_leave();
}

static void ui_detach_change(HWND hwnd)
{
    if (mouse_tracking)
    {
        TRACKMOUSEEVENT tme;
        tme.cbSize = sizeof(TRACKMOUSEEVENT);
        tme.dwFlags = TME_CANCEL | TME_LEAVE;
        tme.hwndTrack = hwnd;
        tme.dwHoverTime = 0;

        if (TrackMouseEvent(&tme))
        {
            mouse_tracking = false;
        }
    }

    ReleaseCapture();
    WinApp_cursor_outside_client = true;
    UI_forget_mouse_position();

    if (Settings_current.windows.ui_detached && Settings_current.display.full_screen) // && strncmp(Settings_current.windows.main_monitor, Settings_current.windows.ui_monitor, SETTINGS_MONITOR_SIZE) == 0
    {
        WINDOWPLACEMENT wp = { 0 };
        wp.length = sizeof(wp);

        if (GetWindowPlacement(WinApp_main_window, &wp))
        {
            HMONITOR hmon = MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONULL);

            if (GetWindowPlacement(WinApp_ui_window, &wp) && hmon == MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONULL))
            {
                Display_set_full_screen(false);
            }
        }
    }
}

// The keys pressed with Alt arrive as WM_SYSKEYDOWN and WM_SYSKEYUP. The WM_SYSCHAR between them is ignored: it brings a character,
// not a key, and the lowercase letters have the codes of the function keys ('t' is VK_F5)
static LRESULT keyboard_proc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param)
{
    (void)hwnd;

    switch (message)
    {
        case WM_SYSKEYDOWN:
            if (w_param == VK_F4 && (HIWORD(l_param) & KF_ALTDOWN))
            {
                break;
            }

            UI_process_input_keyboard(w_param & 0xff, true, HIWORD(l_param));
            break;

        case WM_SYSKEYUP:
            UI_process_input_keyboard(w_param & 0xff, false, HIWORD(l_param));
            break;

        case WM_KEYDOWN:
            UI_process_input_keyboard(w_param & 0xff, true, HIWORD(l_param) & KF_REPEAT);
            break;

        case WM_KEYUP:
            UI_process_input_keyboard(w_param & 0xff, false, HIWORD(l_param) & KF_REPEAT);
            break;

        case WM_CHAR:
        {
            UI_process_input_character(w_param & 0xff, (HIWORD(l_param) & KF_UP) == 0);
            break;
        }
    }

    return 1;
}

static LRESULT main_mouse_proc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param)
{
    switch (message)
    {
        case WM_LBUTTONDOWN:
            UI_process_input_mouse_button(0, true);
            SetCapture(hwnd);
            return 0;

        case WM_RBUTTONDOWN:
            UI_process_input_mouse_button(1, true);
            return 0;

        case WM_MBUTTONDOWN:
            UI_process_input_mouse_button(2, true);
            return 0;

        case WM_LBUTTONUP:
            UI_process_input_mouse_button(0, false);
            ReleaseCapture();
            return 0;

        case WM_RBUTTONUP:
            UI_process_input_mouse_button(1, false);
            return 0;

        case WM_MBUTTONUP:
            UI_process_input_mouse_button(2, false);
            return 0;

        case WM_LBUTTONDBLCLK:
            UI_process_input_mouse_dbl_click();
            return 0;

        case WM_MOUSEWHEEL:
        {
            int16_t delta = GET_WHEEL_DELTA_WPARAM(w_param);
            if (GET_KEYSTATE_WPARAM(w_param) & MK_SHIFT)
            {
                UI_process_input_mouse_wheel(delta, 0);
            }
            else
            {
                UI_process_input_mouse_wheel(0, delta);
            }
            return 0;
        }

        case WM_MOUSEMOVE:
        {
            const int x = GET_X_LPARAM(l_param);
            const int y = GET_Y_LPARAM(l_param);

            UI_process_input_mouse_position(x, y);

            RECT rect;
            GetClientRect(hwnd, &rect);
            if (x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom)
            {
                SetCursor(cursor_none);
                WinApp_cursor_outside_client = false;
                UI_process_input_mouse_enter();
            }
            else
            {
                leave_client_window();
            }

            if (!mouse_tracking)
            {
                TRACKMOUSEEVENT tme;
                tme.cbSize = sizeof(TRACKMOUSEEVENT);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                tme.dwHoverTime = 0;

                if (TrackMouseEvent(&tme))
                {
                    mouse_tracking = true;
                }
            }

            return 0;
        }

        case WM_MOUSELEAVE:
            mouse_tracking = false;
            leave_client_window();
            return 0;

        case WM_KILLFOCUS:
            leave_client_window();
            break;
    }

    return 1;
}

static LRESULT CALLBACK ui_window_proc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param)
{
    switch (message)
    {
        case WM_UI_DETACH_CHANGE:
            ui_detach_change(hwnd);
            return 0;

        case WM_CLOSE:
            WinApp_toggle_detach_ui();
            return 0;

        case WM_SIZE:
            if (w_param != SIZE_MINIMIZED)
            {
                UI_set_viewport(LOWORD(l_param), HIWORD(l_param));
            }
            return 0;
    }

    if (!main_mouse_proc(hwnd, message, w_param, l_param))
    {
        return 0;
    }

    if (!keyboard_proc(hwnd, message, w_param, l_param))
    {
        return 0;
    }

    return DefWindowProc(hwnd, message, w_param, l_param);
}

void WinApp_save_main_window_rect(const RECT* rect)
{
    Settings_current.windows.main_left = rect->left;
    Settings_current.windows.main_top = rect->top;
    Settings_current.windows.main_width = rect->right - rect->left;
    Settings_current.windows.main_height = rect->bottom - rect->top;
}

static void save_windows_layout(void)
{
    HMONITOR hmon;

    MONITORINFOEX mi;
    mi.cbSize = sizeof(mi);

    WINDOWPLACEMENT wp = { 0 };
    wp.length = sizeof(wp);

    if (GetWindowPlacement(WinApp_main_window, &wp))
    {
        hmon = MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfo(hmon, (MONITORINFO*)&mi);
        strcpy_s(Settings_current.windows.main_monitor, SETTINGS_MONITOR_SIZE, mi.szDevice);

        Settings_current.windows.main_status = wp.showCmd;
        if (!Settings_current.display.full_screen)
        {
            WinApp_save_main_window_rect(&wp.rcNormalPosition);
        }
    }

    if (Settings_current.windows.ui_detached && GetWindowPlacement(WinApp_ui_window, &wp))
    {
        hmon = MonitorFromRect(&wp.rcNormalPosition, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfo(hmon, (MONITORINFO*)&mi);
        strcpy_s(Settings_current.windows.ui_monitor, SETTINGS_MONITOR_SIZE, mi.szDevice);

        Settings_current.windows.ui_status = wp.showCmd;
        Settings_current.windows.ui_left = wp.rcNormalPosition.left;
        Settings_current.windows.ui_top = wp.rcNormalPosition.top;
        Settings_current.windows.ui_width = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
        Settings_current.windows.ui_height = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    }
}

static LRESULT CALLBACK main_window_proc(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param)
{
    switch (message)
    {
        case WM_UI_DETACH_CHANGE:
            ui_detach_change(hwnd);
            return 0;

        case WM_DESTROY:
        {
            save_windows_layout();
            PostQuitMessage(0);
            return 0;
        }

        case WM_CLOSE:
            Main_stop();
            DestroyWindow(hwnd);
            return 0;

        case WM_GETMINMAXINFO:
        {
            MINMAXINFO* mmi = (MINMAXINFO*)l_param;
            mmi->ptMinTrackSize.x = MAIN_WINDOW_MIN_WIDTH;
            mmi->ptMinTrackSize.y = MAIN_WINDOW_MIN_HEIGHT;
            return 0;
        }

        case WM_SIZE:
            if (w_param != SIZE_MINIMIZED)
            {
                Display_set_viewport((float)LOWORD(l_param), (float)HIWORD(l_param));
            }
            return 0;

        case WM_DEVICECHANGE:
        {
            PDEV_BROADCAST_HDR hdr = (PDEV_BROADCAST_HDR)l_param;
            if (w_param == DBT_DEVICEREMOVECOMPLETE || (w_param == DBT_DEVICEARRIVAL && hdr && hdr->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE))
            {
                Game_controller_update_devices(true, false);
            }
            break;
        }

        case WM_MOUSEMOVE:
        {
            if (Settings_current.windows.ui_detached)
            {
                SetCursor(cursor_arrow);
            }
            break;
        }
    }

    if (!Settings_current.windows.ui_detached)
    {
        if (!main_mouse_proc(hwnd, message, w_param, l_param))
        {
            return 0;
        }
    }

    if (!keyboard_proc(hwnd, message, w_param, l_param))
    {
        return 0;
    }

    return DefWindowProc(hwnd, message, w_param, l_param);
}

bool WinApp_show_error(const char* message)
{
    MessageBoxA(NULL, message, NULL, MB_OK | MB_ICONERROR);
    return false;
}

// Called from WinMain (entry.c) once the CPU is known to support AVX2. Never inlined into WinMain, so none of the
// AVX2 code of this function can run before that check.
__declspec(noinline) int WinApp_main(HINSTANCE instance, HINSTANCE prev_instance, LPSTR cmd_line, int cmd_show)
{
    (void)prev_instance;
    (void)cmd_line;
    (void)cmd_show;

    #ifdef _CRTDBG_MAP_ALLOC
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
    #endif

    // Hidden option to train the PGO profile: no window, and the settings are neither read nor saved
    if (__argc == 4 && strcmp(__argv[1], PGO_TRAIN_OPTION) == 0)
    {
        return Pgo_train_run(__argv[2], __argv[3]);
    }

    int exit_code = 1;

    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);

    Paths_init();
    Settings_init();

    cursor_arrow = LoadCursor(NULL, IDC_ARROW);
    cursor_none = NULL;

    // Register main window class
    WNDCLASSEX main_window_class = { 0 };
    main_window_class.cbSize = sizeof(main_window_class);
    main_window_class.style = CS_OWNDC | CS_DBLCLKS;
    main_window_class.lpfnWndProc = main_window_proc;
    main_window_class.hInstance = instance;
    main_window_class.hCursor = cursor_none;
    main_window_class.lpszClassName = MAIN_WINDOW_CLASS_NAME;

    if (!RegisterClassEx(&main_window_class))
    {
        const DWORD err = GetLastError();
        if (err != ERROR_CLASS_ALREADY_EXISTS)
        {
            WinApp_show_error("Error registering main window class");
            goto exit_2;
        }
    }

    // Register ui window class
    WNDCLASSEX ui_window_class = { 0 };
    ui_window_class.cbSize = sizeof(ui_window_class);
    ui_window_class.style = CS_OWNDC | CS_DBLCLKS;
    ui_window_class.lpfnWndProc = ui_window_proc;
    ui_window_class.hInstance = instance;
    ui_window_class.hCursor = cursor_none;
    ui_window_class.lpszClassName = UI_WINDOW_CLASS_NAME;

    if (!RegisterClassEx(&ui_window_class))
    {
        const DWORD err = GetLastError();
        if (err != ERROR_CLASS_ALREADY_EXISTS)
        {
            WinApp_show_error("Error registering ui window class");
            goto exit_2;
        }
    }

    // Normalize offscreen coordinates

    RECT rc =
    {
        Settings_current.windows.main_left,
        Settings_current.windows.main_top,
        Settings_current.windows.main_left + Settings_current.windows.main_width,
        Settings_current.windows.main_top + Settings_current.windows.main_height
    };

    HMONITOR hmon = MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);

    // Default size and position
    if (hmon == NULL || (rc.left == 0 && rc.top == 0 && rc.right == 0 && rc.bottom == 0))
    {
        Settings_current.windows.main_left = (GetSystemMetrics(SM_CXSCREEN) - MAIN_WINDOW_DEFAULT_WIDTH) / 2;
        Settings_current.windows.main_top = (GetSystemMetrics(SM_CYSCREEN) - MAIN_WINDOW_DEFAULT_HEIGHT) / 2;
        Settings_current.windows.main_width = MAIN_WINDOW_DEFAULT_WIDTH;
        Settings_current.windows.main_height = MAIN_WINDOW_DEFAULT_HEIGHT;
    }

    rc.left = Settings_current.windows.ui_left;
    rc.top = Settings_current.windows.ui_top;
    rc.right = Settings_current.windows.ui_left + Settings_current.windows.ui_width;
    rc.bottom = Settings_current.windows.ui_top + Settings_current.windows.ui_height;

    hmon = MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);

    // Default size and position
    if (hmon == NULL || (rc.left == 0 && rc.top == 0 && rc.right == 0 && rc.bottom == 0))
    {
        Settings_current.windows.ui_left = CW_USEDEFAULT;
        Settings_current.windows.ui_top = CW_USEDEFAULT;
        Settings_current.windows.ui_width = CW_USEDEFAULT;
        Settings_current.windows.ui_height = CW_USEDEFAULT;
    }

    WinApp_instance = instance;

    // Create the main window
    WinApp_main_window = CreateWindowExA(
        0,
        MAIN_WINDOW_CLASS_NAME,
        MAIN_WINDOW_TITLE,
        WS_OVERLAPPEDWINDOW,
        Settings_current.windows.main_left,
        Settings_current.windows.main_top,
        Settings_current.windows.main_width,
        Settings_current.windows.main_height,
        NULL,
        NULL,
        WinApp_instance,
        NULL
    );

    if (WinApp_main_window == NULL)
    {
        WinApp_show_error("Error creating main window instance");
        goto exit_2;
    }

    // Create the ui window
    WinApp_ui_window = CreateWindowExA(
        0,
        UI_WINDOW_CLASS_NAME,
        UI_WINDOW_TITLE,
        WS_OVERLAPPEDWINDOW,
        Settings_current.windows.ui_left,
        Settings_current.windows.ui_top,
        Settings_current.windows.ui_width,
        Settings_current.windows.ui_height,
        NULL,
        NULL,
        WinApp_instance,
        NULL
    );

    if (WinApp_ui_window == NULL)
    {
        WinApp_show_error("Error creating ui window instance");
        goto exit_2;
    }

    if (!Main_init())
    {
        goto exit_1;
    }

    if (Settings_current.display.full_screen)
    {
        Display_set_full_screen(1);
    }

    // Show main window
    ShowWindow(WinApp_main_window, Settings_current.display.full_screen ? SW_SHOWNORMAL : Settings_current.windows.main_status);
    UpdateWindow(WinApp_main_window);

    // Show ui window
    if (Settings_current.windows.ui_detached)
    {
        ShowWindow(WinApp_ui_window, Settings_current.windows.ui_status);
        UpdateWindow(WinApp_ui_window);
    }

    DEV_BROADCAST_DEVICEINTERFACE filter = { 0 };

    filter.dbcc_size = sizeof(filter);
    filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    filter.dbcc_classguid.Data1 = 0x4D1E55B2L;
    filter.dbcc_classguid.Data2 = 0xF16F;
    filter.dbcc_classguid.Data3 = 0x11CF;
    filter.dbcc_classguid.Data4[0] = 0x88;
    filter.dbcc_classguid.Data4[1] = 0xCB;
    filter.dbcc_classguid.Data4[2] = 0x00;
    filter.dbcc_classguid.Data4[3] = 0x11;
    filter.dbcc_classguid.Data4[4] = 0x11;
    filter.dbcc_classguid.Data4[5] = 0x00;
    filter.dbcc_classguid.Data4[6] = 0x00;
    filter.dbcc_classguid.Data4[7] = 0x30;

    device_notify = RegisterDeviceNotification(WinApp_main_window, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);

    // Start emulation
    if (!Main_start())
    {
        goto exit_1;
    }

    // Run the message loop.
    MSG msg = { 0 };
    while (GetMessage(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    // Save settings
    Settings_save();

    exit_code = 0;

    // Exit points and clean-up

exit_1:
    Main_clean_up();

exit_2:
    Paths_clean_up();
    clean_up();

    if (device_notify)
    {
        UnregisterDeviceNotification(device_notify);
        device_notify = NULL;
    }

    // Re-enable screen saver and sleep
    SetThreadExecutionState(ES_CONTINUOUS);

    return exit_code;
}

void WinApp_toggle_detach_ui(void)
{
    Settings_current.windows.ui_detached = !Settings_current.windows.ui_detached;

    if (Settings_current.windows.ui_detached)
    {
        PostMessage(WinApp_main_window, WM_UI_DETACH_CHANGE, 0, 0);
        ShowWindow(WinApp_ui_window, SW_NORMAL);

        RECT rect;
        GetClientRect(WinApp_ui_window, &rect);
        UI_set_viewport(rect.right - rect.left, rect.bottom - rect.top);
    }
    else
    {
        PostMessage(WinApp_ui_window, WM_UI_DETACH_CHANGE, 0, 0);
        ShowWindow(WinApp_ui_window, SW_HIDE);

        RECT rect;
        GetClientRect(WinApp_main_window, &rect);
        Display_set_viewport((float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
    }
}
