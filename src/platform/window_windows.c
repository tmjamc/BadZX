#include <windows.h> // Before GLFW, which defines some of its macros if they are missing
#include "window_windows.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SHUTDOWN_REASON L"A disk, a tape, a recording or another file isn't saved yet."

static WNDPROC glfw_window_proc; // The same for all the windows of GLFW
static HWND shutdown_window; // The one that answers when Windows is going to close the session
static bool (*is_unsaved)(void);
static void (*shut_down)(void);

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM w_param, LPARAM l_param)
{
    if (message == WM_SYSCHAR && w_param == VK_RETURN)
    {
        return 0;
    }

    // ALT alone (also AltGr) or with another character, and F10
    if (message == WM_SYSCOMMAND && (w_param & 0xfff0) == SC_KEYMENU && l_param != ' ')
    {
        return 0;
    }

    // Windows shuts down, restarts or signs out. It shows the reason, and the user can go back or continue anyway
    if (message == WM_QUERYENDSESSION && window == shutdown_window && is_unsaved())
    {
        ShutdownBlockReasonCreate(window, SHUTDOWN_REASON);
        return FALSE;
    }

    if (message == WM_ENDSESSION && window == shutdown_window)
    {
        if (w_param)
        {
            shut_down();
            return 0;
        }

        // The user went back
        ShutdownBlockReasonDestroy(window);
    }

    return CallWindowProcW(glfw_window_proc, window, message, w_param, l_param);
}

// The menu of the window is only for Alt + Space (GLFW_WIN32_KEYBOARD_MENU). Windows also enters it when ALT is released alone, which stops
// the main thread and the picture, and with Alt + a character it looks for an item, and beeps without one
void Window_windows_limit_menu(GLFWwindow* window)
{
    glfw_window_proc = (WNDPROC)SetWindowLongPtrW(glfwGetWin32Window(window), GWLP_WNDPROC, (LONG_PTR)window_proc);
}

void Window_windows_set_shutdown_actions(GLFWwindow* window, bool (*unsaved)(void), void (*on_shutdown)(void))
{
    is_unsaved = unsaved;
    shut_down = on_shutdown;
    shutdown_window = glfwGetWin32Window(window);
}

bool Window_windows_restores_maximized(GLFWwindow* window)
{
    WINDOWPLACEMENT placement = { .length = sizeof(placement) };
    return GetWindowPlacement(glfwGetWin32Window(window), &placement) && placement.showCmd == SW_SHOWMINIMIZED && (placement.flags & WPF_RESTORETOMAXIMIZED);
}
