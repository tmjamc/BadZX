#include "app.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "settings.h"
#include "paths.h"
#include "platform.h"
#include "str.h"
#include "keyboard.h"
#include "kempston_mouse.h"
#include "main.h"
#include "display.h"
#include "game_controller.h"
#include "ui_main.h"
#include "pgo_train.h"
#include "measure.h"
#include "debug_server.h"
#ifdef _WIN32
#include "window_windows.h"
#endif
#ifdef __linux__
#include "window_x11.h"
#include "ui_text.h"
#include "resources.h"
#endif
#ifdef __APPLE__
#include "window_macos.h"
#endif

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WINDOW_TITLE        "BadZX"
#define WHEEL_UNITS         120  // Of the UI, for each step of the wheel
#define FRAMES_PER_SECOND   50
#define CONTROLLER_POLL_SECONDS 0.004 // While a controller is connected

#define CAPS_LOCK_TICKS     (PLATFORM_TICKS_PER_SECOND * 60 / 1000) // Three frames

// What the other threads ask the main thread, the only one that can use the windows
#define REQUEST_CLOSE       0x01
#define REQUEST_FULL_SCREEN 0x02
#define REQUEST_UI_DETACH   0x04
#define REQUEST_COPY        0x08
#define REQUEST_PASTE       0x10
#define REQUEST_RATE        0x20
#define REQUEST_UI_SCALE    0x40
#define REQUEST_UI_CLOSE    0x80
#define REQUEST_ASK_CLOSE   0x100
#define REQUEST_MOUSE       0x200

#define CLOSE_QUESTION_SECONDS 2 // Closing again after this time without an answer of the emulation thread closes without asking

// Position and size of the client area
typedef struct
{
    int x;
    int y;
    int width;
    int height;
} WindowRect;

// The width of each side of the frame of a window
typedef struct
{
    int left;
    int top;
    int right;
    int bottom;
} WindowFrame;

typedef struct
{
    int key;
    uint8_t code;
} KeyCode;

static const KeyCode KEY_CODES[] =
{
    { GLFW_KEY_BACKSPACE, KEYBOARD_KEY_BACKSPACE }, { GLFW_KEY_TAB, KEYBOARD_KEY_TAB }, { GLFW_KEY_ENTER, KEYBOARD_KEY_RETURN }, { GLFW_KEY_KP_ENTER, KEYBOARD_KEY_RETURN },
    { GLFW_KEY_LEFT_SHIFT, KEYBOARD_KEY_SHIFT }, { GLFW_KEY_RIGHT_SHIFT, KEYBOARD_KEY_SHIFT },
    { GLFW_KEY_LEFT_CONTROL, KEYBOARD_KEY_CONTROL }, { GLFW_KEY_RIGHT_CONTROL, KEYBOARD_KEY_CONTROL },
    { GLFW_KEY_LEFT_ALT, KEYBOARD_KEY_ALT }, { GLFW_KEY_RIGHT_ALT, KEYBOARD_KEY_ALT },
    { GLFW_KEY_CAPS_LOCK, KEYBOARD_KEY_CAPS_LOCK }, { GLFW_KEY_ESCAPE, KEYBOARD_KEY_ESCAPE }, { GLFW_KEY_SPACE, KEYBOARD_KEY_SPACE },
    { GLFW_KEY_PAGE_UP, KEYBOARD_KEY_PAGE_UP }, { GLFW_KEY_PAGE_DOWN, KEYBOARD_KEY_PAGE_DOWN },
    { GLFW_KEY_END, KEYBOARD_KEY_END }, { GLFW_KEY_HOME, KEYBOARD_KEY_HOME },
    { GLFW_KEY_LEFT, KEYBOARD_KEY_LEFT }, { GLFW_KEY_UP, KEYBOARD_KEY_UP }, { GLFW_KEY_RIGHT, KEYBOARD_KEY_RIGHT }, { GLFW_KEY_DOWN, KEYBOARD_KEY_DOWN },
    { GLFW_KEY_INSERT, KEYBOARD_KEY_INSERT }, { GLFW_KEY_DELETE, KEYBOARD_KEY_DELETE },
    { GLFW_KEY_F1, KEYBOARD_KEY_F1 }, { GLFW_KEY_F2, KEYBOARD_KEY_F2 }, { GLFW_KEY_F3, KEYBOARD_KEY_F3 }, { GLFW_KEY_F4, KEYBOARD_KEY_F4 },
    { GLFW_KEY_F5, KEYBOARD_KEY_F5 }, { GLFW_KEY_F6, KEYBOARD_KEY_F6 }, { GLFW_KEY_F7, KEYBOARD_KEY_F7 }, { GLFW_KEY_F8, KEYBOARD_KEY_F8 },
    { GLFW_KEY_F9, KEYBOARD_KEY_F9 }, { GLFW_KEY_F10, KEYBOARD_KEY_F10 }, { GLFW_KEY_F11, KEYBOARD_KEY_F11 }, { GLFW_KEY_F12, KEYBOARD_KEY_F12 },
};

// The numeric keypad without the number lock
static const KeyCode KEYPAD_CODES[] =
{
    { GLFW_KEY_KP_0, KEYBOARD_KEY_INSERT }, { GLFW_KEY_KP_DECIMAL, KEYBOARD_KEY_DELETE },
    { GLFW_KEY_KP_1, KEYBOARD_KEY_END }, { GLFW_KEY_KP_2, KEYBOARD_KEY_DOWN }, { GLFW_KEY_KP_3, KEYBOARD_KEY_PAGE_DOWN },
    { GLFW_KEY_KP_4, KEYBOARD_KEY_LEFT }, { GLFW_KEY_KP_6, KEYBOARD_KEY_RIGHT },
    { GLFW_KEY_KP_7, KEYBOARD_KEY_HOME }, { GLFW_KEY_KP_8, KEYBOARD_KEY_UP }, { GLFW_KEY_KP_9, KEYBOARD_KEY_PAGE_UP },
};

GLFWwindow* App_main_window = NULL;
GLFWwindow* App_ui_window = NULL;
bool App_cursor_outside_client = false;
float App_main_window_scale = 1.0f;
float App_ui_window_scale = 1.0f;
int App_ui_window_width = 0; // Also maximized
int App_ui_window_height = 0;
int App_refresh_rates[APP_REFRESH_RATES_MAX];
int App_refresh_rate_count = 0;

static Platform_Atomic requests;

static Platform_Lock copied_text_lock = PLATFORM_LOCK_INIT;
static char* copied_text = NULL; // Waiting for the main thread

static Platform_Atomic ask_before_close;
static Platform_Atomic close_question;
static int64_t close_question_tick;

static Platform_Atomic requested_refresh_rate;
static Platform_Atomic change_refresh_rate_back;
static int previous_refresh_rate = 0; // 0 if it wasn't changed
static bool session_started = false; // Until the emulation stops and the settings are saved
static bool settings_failed = false;

static WindowRect main_rect; // The normal ones: not maximized, minimized nor in full screen
static WindowRect ui_rect;
static WindowFrame main_frame;
static WindowFrame ui_frame;
static bool full_screen = false;
static Platform_Atomic mouse_captured; // What was asked for
static bool pointer_captured = false; // What the window has
static int captured_x; // The last position sent, in pixels
static int captured_y;

static uint8_t held_codes[GLFW_KEY_LAST + 1]; // The code sent when each key was pressed, 0 if it's not pressed

static void add_request(long request)
{
    Platform_atomic_or(&requests, request);
    glfwPostEmptyEvent();
}

#pragma region Keyboard
static uint8_t find_code(const KeyCode* codes, size_t count, int key)
{
    for (size_t i = 0; i < count; i++)
    {
        if (codes[i].key == key)
        {
            return codes[i].code;
        }
    }

    return 0;
}

// GLFW gives the position of the key, with the name that it has on a US keyboard. The letters are the ones of the layout of the user.
// Returns 0 for the keys that BadZX doesn't use
static uint8_t get_code(int key, int scancode, int mods)
{
    if (key >= GLFW_KEY_0 && key <= GLFW_KEY_9)
    {
        return (uint8_t)key;
    }

    const char* name = glfwGetKeyName(key, scancode);
    if (name != NULL && name[1] == '\0' && ((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= 'A' && name[0] <= 'Z')))
    {
        return (uint8_t)(name[0] & ~0x20);
    }

    // A layout with other letters (Greek, Cyrillic): their positions
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z && (name == NULL || (uint8_t)name[0] >= 0x80))
    {
        return (uint8_t)key;
    }

    if ((mods & GLFW_MOD_NUM_LOCK) == 0)
    {
        const uint8_t code = find_code(KEYPAD_CODES, sizeof(KEYPAD_CODES) / sizeof(KEYPAD_CODES[0]), key);
        if (code != 0)
        {
            return code;
        }
    }

    return find_code(KEY_CODES, sizeof(KEY_CODES) / sizeof(KEY_CODES[0]), key);
}

// Several keys can have the same code (both SHIFT). AltGr is also CONTROL, as in Windows
static bool is_code_held(uint8_t code)
{
    if (code == KEYBOARD_KEY_CONTROL && held_codes[GLFW_KEY_RIGHT_ALT] != 0)
    {
        return true;
    }

    return memchr(held_codes, code, sizeof(held_codes)) != NULL;
}

static void release_code(uint8_t code)
{
    if (!is_code_held(code))
    {
        UI_process_input_keyboard(code, false, false);
    }
}

#ifdef __APPLE__
// Command + another key is a shortcut of the UI, as with CONTROL on the other systems, but the Spectrum doesn't receive it.
// Returns false if the key is processed as usual
static bool process_mac_key(GLFWwindow* window, int key, int scancode, int action, int mods)
{
    // macOS tells when its light goes on and off, not when the key is pressed and released. It isn't one of those when GLFW releases the
    // keys because the window lost the focus
    if (key == GLFW_KEY_CAPS_LOCK)
    {
        if (glfwGetWindowAttrib(window, GLFW_FOCUSED))
        {
            UI_process_input_keyboard(KEYBOARD_KEY_CAPS_LOCK, true, false);
            const int64_t end = Platform_get_ticks() + CAPS_LOCK_TICKS;
            while (Platform_get_ticks() < end)
            {
                Platform_wait_briefly();
            }
            UI_process_input_keyboard(KEYBOARD_KEY_CAPS_LOCK, false, false);
        }
        return true;
    }

    const bool modifier = key >= GLFW_KEY_LEFT_SHIFT && key <= GLFW_KEY_RIGHT_SUPER;
    if (action == GLFW_RELEASE || modifier || held_codes[key] != 0)
    {
        return false;
    }

    if (mods & GLFW_MOD_SUPER)
    {
        const uint8_t code = get_code(key, scancode, mods);
        if (code != 0 && code < KEYBOARD_KEY_F1)
        {
            UI_process_input_shortcut(code);
        }
        return true;
    }

    // Still held after releasing Command
    return action == GLFW_REPEAT;
}
#endif

static void on_key(GLFWwindow* window, int key, int scancode, int action, int mods)
{
    if (key < 0 || key > GLFW_KEY_LAST)
    {
        return;
    }

#ifdef __APPLE__
    if (process_mac_key(window, key, scancode, action, mods))
    {
        return;
    }
#else
    (void)window;
#endif

    // The code sent when it was pressed, even if the layout or the number lock changed meanwhile
    if (action == GLFW_RELEASE)
    {
        const uint8_t code = held_codes[key];
        held_codes[key] = 0;

        if (code != 0)
        {
            release_code(code);

            if (key == GLFW_KEY_RIGHT_ALT)
            {
                release_code(KEYBOARD_KEY_CONTROL);
            }
        }

        return;
    }

    const uint8_t code = held_codes[key] != 0 ? held_codes[key] : get_code(key, scancode, mods);

    // Alt + F4 and Alt + Space (the menu of the window, which takes the release of the key) are for the system
    if (code == 0 || ((key == GLFW_KEY_F4 || key == GLFW_KEY_SPACE) && (mods & GLFW_MOD_ALT)))
    {
        return;
    }

    held_codes[key] = code;

    if (key == GLFW_KEY_RIGHT_ALT)
    {
        UI_process_input_keyboard(KEYBOARD_KEY_CONTROL, true, action == GLFW_REPEAT);
    }

    UI_process_input_keyboard(code, true, action == GLFW_REPEAT);
}

static void on_char(GLFWwindow* window, unsigned int character)
{
    (void)window;
    UI_process_input_character(character, true);
}
#pragma endregion

#pragma region Mouse
// The window that shows the UI hides the pointer of the system: the UI draws its own
static bool has_ui(const GLFWwindow* window)
{
    return Settings_current.windows.ui_detached ? window == App_ui_window : window == App_main_window;
}

// The pixels of each unit of the size of a window and of the positions in it. They are the same but on the Retina screens of macOS
static float get_pixels_per_unit(GLFWwindow* window)
{
    int width;
    int pixels;
    glfwGetWindowSize(window, &width, NULL);
    glfwGetFramebufferSize(window, &pixels, NULL);
    return width > 0 && pixels > 0 ? (float)pixels / width : 1.0f;
}

// What has moved since the last time, in pixels. GLFW doesn't move the pointer while it's captured, and its position has no limits
static void send_mouse_movement(double x, double y)
{
    const float pixels = get_pixels_per_unit(App_main_window);
    const int pixel_x = (int)(x * pixels);
    const int pixel_y = (int)(y * pixels);
    UI_process_input_spectrum_mouse_move(pixel_x - captured_x, pixel_y - captured_y);
    captured_x = pixel_x;
    captured_y = pixel_y;
}

static void leave_client_area(GLFWwindow* window)
{
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

    // GLFW doesn't change it outside the window, where the mouse can be while a button is held
    Platform_show_pointer();

    App_cursor_outside_client = true;
    UI_process_input_mouse_leave();
}

static void on_mouse_position(GLFWwindow* window, double x, double y)
{
    if (pointer_captured)
    {
        if (window == App_main_window)
        {
            send_mouse_movement(x, y);
        }
        return;
    }

    if (!has_ui(window))
    {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        return;
    }

    const float pixels = get_pixels_per_unit(window);
    UI_process_input_mouse_position((int)(x * pixels), (int)(y * pixels));

    int width;
    int height;
    glfwGetWindowSize(window, &width, &height);

    if (x >= 0.0 && x <= width && y >= 0.0 && y <= height)
    {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
        App_cursor_outside_client = false;
        UI_process_input_mouse_enter();
    }
    else
    {
        leave_client_area(window);
    }
}

// As App_capture_mouse asked
static void update_mouse_capture(void)
{
    const bool focused = glfwGetWindowAttrib(App_main_window, GLFW_FOCUSED);
    if (!focused)
    {
        Platform_atomic_store(&mouse_captured, false);
    }

    const bool capture = Platform_atomic_load(&mouse_captured) != 0;
    if (capture == pointer_captured)
    {
        return;
    }

    pointer_captured = capture;
    glfwSetInputMode(App_main_window, GLFW_CURSOR, capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);

    double x;
    double y;
    glfwGetCursorPos(App_main_window, &x, &y);

    if (capture)
    {
        App_cursor_outside_client = true;
        UI_forget_mouse_position();

        const float pixels = get_pixels_per_unit(App_main_window);
        captured_x = (int)(x * pixels);
        captured_y = (int)(y * pixels);
    }
    else if (focused)
    {
        on_mouse_position(App_main_window, x, y);
    }
}

static void on_mouse_enter(GLFWwindow* window, int entered)
{
    if (!entered && !pointer_captured && has_ui(window))
    {
        leave_client_area(window);
    }
}

// GLFW has no double click. The third click in a row is a normal one again
static bool is_double_click(GLFWwindow* window)
{
    static const GLFWwindow* last_window = NULL; // NULL after a double click
    static int64_t last_tick = 0;
    static double last_x = 0.0;
    static double last_y = 0.0;

    double x;
    double y;
    glfwGetCursorPos(window, &x, &y);
    const int64_t tick = Platform_get_ticks();

    const bool double_click = window == last_window && Platform_is_double_click(tick - last_tick, (int)(x - last_x), (int)(y - last_y));

    last_window = double_click ? NULL : window;
    last_tick = tick;
    last_x = x;
    last_y = y;

    return double_click;
}

static void on_mouse_button(GLFWwindow* window, int button, int action, int mods)
{
    (void)mods;

    if (button > GLFW_MOUSE_BUTTON_MIDDLE)
    {
        return;
    }

    if (pointer_captured && window == App_main_window)
    {
        UI_process_input_spectrum_mouse_button((uint8_t)button, action != GLFW_RELEASE);
        return;
    }

    // The click that detached the UI is released in the window that had it
    if (action == GLFW_RELEASE)
    {
        UI_process_input_mouse_button((uint8_t)button, false);
    }
    else if (has_ui(window))
    {
        if (button == GLFW_MOUSE_BUTTON_LEFT && is_double_click(window))
        {
            UI_process_input_mouse_dbl_click();
        }
        else
        {
            UI_process_input_mouse_button((uint8_t)button, true);
        }
    }
    else if (button == GLFW_MOUSE_BUTTON_LEFT && window == App_main_window)
    {
        UI_process_input_screen_click();
    }
}

static void on_scroll(GLFWwindow* window, double x, double y)
{
    if (pointer_captured && window == App_main_window)
    {
        UI_process_input_spectrum_mouse_wheel((int16_t)(y * KEMPSTON_MOUSE_WHEEL_STEP));
        return;
    }

    if (!has_ui(window))
    {
        return;
    }

    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS)
    {
        x += y;
        y = 0.0;
    }

    UI_process_input_mouse_wheel((int16_t)(x * WHEEL_UNITS), (int16_t)(y * WHEEL_UNITS));
}

static void on_focus(GLFWwindow* window, int focused)
{
    // The refresh rate can have changed meanwhile
    if (focused)
    {
        add_request(REQUEST_FULL_SCREEN);
    }

    if (!focused && window == App_main_window)
    {
        update_mouse_capture();
    }

    if (!focused && has_ui(window))
    {
        leave_client_area(window);
    }
}
#pragma endregion

#pragma region Windows
static void update_rect(GLFWwindow* window)
{
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) || glfwGetWindowAttrib(window, GLFW_MAXIMIZED) || (window == App_main_window && full_screen))
    {
        return;
    }

    WindowRect* rect = window == App_main_window ? &main_rect : &ui_rect;
    glfwGetWindowPos(window, &rect->x, &rect->y);
    glfwGetWindowSize(window, &rect->width, &rect->height);
}

static void on_position(GLFWwindow* window, int x, int y)
{
    (void)x;
    (void)y;
    update_rect(window);

    // It can be in another monitor (Windows + Shift + an arrow key)
    if (full_screen && window == App_main_window)
    {
        add_request(REQUEST_FULL_SCREEN);
    }
}

static void on_size(GLFWwindow* window, int width, int height)
{
    (void)width;
    (void)height;
    update_rect(window);
}

static void on_framebuffer_size(GLFWwindow* window, int width, int height)
{
    // Minimized
    if (width == 0 || height == 0)
    {
        return;
    }

    if (window == App_main_window)
    {
        Display_set_viewport((float)width, (float)height);
    }
    else
    {
        App_ui_window_width = width;
        App_ui_window_height = height;
    }
}

static void on_main_window_close(GLFWwindow* window)
{
    if (!Platform_atomic_load(&ask_before_close))
    {
        return;
    }

    // The emulation thread takes the question in its next frame, unless it's stopped (the sound device doesn't answer)
    const int64_t tick = Platform_get_ticks();
    if (!Platform_atomic_load(&close_question))
    {
        close_question_tick = tick;
    }
    else if (tick - close_question_tick > PLATFORM_TICKS_PER_MILLISECOND * 1000 * CLOSE_QUESTION_SECONDS)
    {
        return;
    }

    glfwSetWindowShouldClose(window, GLFW_FALSE);
    Platform_atomic_store(&close_question, true);
    add_request(REQUEST_ASK_CLOSE);
}

static void on_ui_window_close(GLFWwindow* window)
{
    glfwSetWindowShouldClose(window, GLFW_FALSE);
    add_request(REQUEST_UI_CLOSE);
}

// The monitor that shows the largest part of a rectangle, or NULL if it's outside all of them
static GLFWmonitor* find_monitor(const WindowRect* rect)
{
    int count;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    GLFWmonitor* best = NULL;
    int64_t best_area = 0;

    for (int i = 0; i < count; i++)
    {
        const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
        int x;
        int y;
        glfwGetMonitorPos(monitors[i], &x, &y);

        const int64_t width = min((int64_t)rect->x + rect->width, (int64_t)x + mode->width) - max(rect->x, x);
        const int64_t height = min((int64_t)rect->y + rect->height, (int64_t)y + mode->height) - max(rect->y, y);

        if (width > 0 && height > 0 && width * height > best_area)
        {
            best_area = width * height;
            best = monitors[i];
        }
    }

    return best;
}

static GLFWmonitor* get_window_monitor(GLFWwindow* window)
{
    WindowRect rect;
    glfwGetWindowPos(window, &rect.x, &rect.y);
    glfwGetWindowSize(window, &rect.width, &rect.height);

    GLFWmonitor* monitor = find_monitor(&rect);
    return monitor != NULL ? monitor : glfwGetPrimaryMonitor();
}

static WindowFrame get_window_frame(GLFWwindow* window)
{
    WindowFrame frame;
    glfwGetWindowFrameSize(window, &frame.left, &frame.top, &frame.right, &frame.bottom);
    return frame;
}

// The frame goes with the rect of the window, so it's kept when it has another one: maximized, minimized or in full screen
static void update_frame(GLFWwindow* window)
{
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED) || glfwGetWindowAttrib(window, GLFW_MAXIMIZED) || (window == App_main_window && full_screen))
    {
        return;
    }

    *(window == App_main_window ? &main_frame : &ui_frame) = get_window_frame(window);
}

// The UI must fit in the main window
static void update_size_limits(void)
{
    const WindowFrame frame = get_window_frame(App_main_window);

    const float scale = UI_get_scale(App_main_window_scale) / get_pixels_per_unit(App_main_window);
    int width = (int)(MAIN_WINDOW_MIN_WIDTH * scale);
    int height = (int)(MAIN_WINDOW_MIN_HEIGHT * scale);

    GLFWmonitor* monitor = get_window_monitor(App_main_window);
    if (monitor != NULL)
    {
        int area_width;
        int area_height;
        glfwGetMonitorWorkarea(monitor, NULL, NULL, &area_width, &area_height);
        width = min(width, area_width);
        height = min(height, area_height);
    }

    glfwSetWindowSizeLimits(App_main_window, width - frame.left - frame.right, height - frame.top - frame.bottom, GLFW_DONT_CARE, GLFW_DONT_CARE);
}

// The window moved to a monitor with another scale, or the user changed it. GLFW already changed the size of the window
static void on_content_scale(GLFWwindow* window, float scale_x, float scale_y)
{
    (void)scale_y;

    if (window == App_main_window)
    {
        App_main_window_scale = scale_x;
        update_size_limits();
    }
    else
    {
        App_ui_window_scale = scale_x;
    }
}

static void set_window_rect(GLFWwindow* window, const WindowRect* rect)
{
    glfwSetWindowPos(window, rect->x, rect->y);
    glfwSetWindowSize(window, rect->width, rect->height);
}

// On Windows, a window without frame that fills its monitor. The desktops of the other systems keep their bars and docks over such a
// window, so there it's the full screen of the system, with the mode that the monitor already has
static void enter_full_screen(void)
{
    GLFWmonitor* monitor = get_window_monitor(App_main_window);
    if (monitor == NULL)
    {
        return;
    }

    if (glfwGetWindowAttrib(App_main_window, GLFW_MAXIMIZED))
    {
        glfwRestoreWindow(App_main_window);
    }
    else
    {
        update_frame(App_main_window);
    }

    full_screen = true;

    const GLFWvidmode* mode = glfwGetVideoMode(monitor);

#ifdef _WIN32
    WindowRect rect;
    glfwGetMonitorPos(monitor, &rect.x, &rect.y);
    rect.width = mode->width;
    rect.height = mode->height;

    glfwSetWindowAttrib(App_main_window, GLFW_DECORATED, GLFW_FALSE);
    set_window_rect(App_main_window, &rect);
#else
#ifdef __APPLE__
    glfwShowWindow(App_main_window); // GLFW doesn't show a window that is already in full screen
#endif
    glfwSetWindowMonitor(App_main_window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
#ifdef __linux__
    Window_x11_keep_compositor(App_main_window);
#endif
#endif
}

static void leave_full_screen(void)
{
    const WindowRect rect = main_rect;

#ifdef _WIN32
    glfwSetWindowAttrib(App_main_window, GLFW_DECORATED, GLFW_TRUE);
    set_window_rect(App_main_window, &rect);
#else
    glfwSetWindowMonitor(App_main_window, NULL, rect.x, rect.y, rect.width, rect.height, GLFW_DONT_CARE);
#ifdef __APPLE__
    Window_macos_disable_full_screen_button(App_main_window);
#endif
#endif

    full_screen = false;
    update_size_limits(); // The frame takes part of them
}

// In full screen, a monitor at 50 Hz (or 100, 150...) can show each frame during the same time. A window can't wait for its monitor: with
// several monitors, the system shows it at the rate of another one
static void update_swap_interval(void)
{
    int interval = 0;

    GLFWmonitor* monitor = get_window_monitor(App_main_window);
    const GLFWvidmode* mode = monitor != NULL ? glfwGetVideoMode(monitor) : NULL;
    if (mode != NULL)
    {
        const int refresh_rate = mode->refreshRate;
        Measure_note("%s, on a monitor of %d x %d at %d Hz", full_screen ? "Full screen" : "Window", mode->width, mode->height, refresh_rate);

        if (full_screen && refresh_rate % FRAMES_PER_SECOND == 0)
        {
            interval = refresh_rate / FRAMES_PER_SECOND;
        }
    }

    Display_set_swap_interval(interval);
}

static void update_full_screen(void)
{
    if (Settings_current.display.full_screen != full_screen)
    {
        if (full_screen)
        {
            leave_full_screen();
        }
        else
        {
            enter_full_screen();
        }
    }

    update_swap_interval();
}

static void update_ui_window(void)
{
    App_cursor_outside_client = true;
    UI_forget_mouse_position();

    if (!Settings_current.windows.ui_detached)
    {
#ifdef __APPLE__
        // The other systems give the focus to the main window by themselves
        const bool focused = glfwGetWindowAttrib(App_ui_window, GLFW_FOCUSED);
#endif
        glfwHideWindow(App_ui_window);
#ifdef __APPLE__
        if (focused)
        {
            glfwFocusWindow(App_main_window);
        }
#endif
        return;
    }

    glfwShowWindow(App_ui_window);

    // The main window would cover it
    if (full_screen && get_window_monitor(App_main_window) == get_window_monitor(App_ui_window))
    {
        Settings_current.display.full_screen = false;
        update_full_screen();
    }
}

static void find_refresh_rates(void)
{
    if (!Platform_can_set_refresh_rate())
    {
        return;
    }

    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    const GLFWvidmode* current = monitor != NULL ? glfwGetVideoMode(monitor) : NULL;
    if (current == NULL || current->refreshRate % FRAMES_PER_SECOND == 0)
    {
        return;
    }

    int count;
    const GLFWvidmode* modes = glfwGetVideoModes(monitor, &count);
    for (int i = 0; i < count && App_refresh_rate_count < APP_REFRESH_RATES_MAX; i++)
    {
        const GLFWvidmode* mode = &modes[i];
        if (mode->width == current->width && mode->height == current->height && mode->redBits == current->redBits && mode->refreshRate % FRAMES_PER_SECOND == 0)
        {
            App_refresh_rates[App_refresh_rate_count++] = mode->refreshRate;
        }
    }
}

static void set_refresh_rate(void)
{
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (monitor == NULL)
    {
        return;
    }

    const int current = glfwGetVideoMode(monitor)->refreshRate;
    if (Platform_set_refresh_rate((int)Platform_atomic_load(&requested_refresh_rate)) && Platform_atomic_load(&change_refresh_rate_back))
    {
        previous_refresh_rate = current;
    }

    update_swap_interval();
}

// GLFW only uses the clipboard from the main thread
static char* replace_copied_text(char* text)
{
    Platform_lock(&copied_text_lock);
    char* previous = copied_text;
    copied_text = text;
    Platform_unlock(&copied_text_lock);
    return previous;
}

static void copy_text(void)
{
    char* text = replace_copied_text(NULL);
    if (text != NULL)
    {
        glfwSetClipboardString(NULL, text);
        free(text);
    }
}

static void paste_text(void)
{
    const char* text = glfwGetClipboardString(NULL);
    if (text != NULL)
    {
        UI_process_input_paste(text);
    }
}

static void process_requests(void)
{
    const long pending = Platform_atomic_exchange(&requests, 0);

    if (pending & REQUEST_CLOSE)
    {
        glfwSetWindowShouldClose(App_main_window, GLFW_TRUE);
    }

    // The question can be in the other window, or the window can be minimized
    if (pending & REQUEST_ASK_CLOSE)
    {
        GLFWwindow* window = Settings_current.windows.ui_detached ? App_ui_window : App_main_window;
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED))
        {
            glfwRestoreWindow(window);
        }
        glfwFocusWindow(window);
    }

    // Closing the detached UI attaches it again. Not when both windows are closed at once (Command + Q), or the setting would be saved changed
    if ((pending & REQUEST_UI_CLOSE) && !(pending & REQUEST_ASK_CLOSE) && !glfwWindowShouldClose(App_main_window))
    {
        App_toggle_detach_ui();
    }

    if (pending & REQUEST_FULL_SCREEN)
    {
        update_full_screen();
    }

    if (pending & REQUEST_UI_DETACH)
    {
        update_ui_window();
    }

    if (pending & REQUEST_COPY)
    {
        copy_text();
    }

    if (pending & REQUEST_PASTE)
    {
        paste_text();
    }

    if (pending & REQUEST_RATE)
    {
        set_refresh_rate();
    }

    if (pending & REQUEST_UI_SCALE)
    {
        update_size_limits();
    }

    if (pending & REQUEST_MOUSE)
    {
        update_mouse_capture();
    }
}
#pragma endregion

#pragma region Start and end
// The settings keep the position and size of the windows with their frame. Returns false if no monitor shows any part of the window, or if
// it was never saved (all zeros)
static bool load_rect(GLFWwindow* window, WindowRect* rect, int left, int top, int width, int height)
{
    const WindowRect saved = { left, top, width, height };
    if (find_monitor(&saved) == NULL)
    {
        return false;
    }

    // In its monitor before asking for the frame, whose size depends on the scale
    glfwSetWindowPos(window, left, top);

    const WindowFrame frame = get_window_frame(window);
    rect->x = left + frame.left;
    rect->y = top + frame.top;
    rect->width = max(width - frame.left - frame.right, 1);
    rect->height = max(height - frame.top - frame.bottom, 1);
    return true;
}

static void save_rect(const WindowRect* rect, const WindowFrame* frame, int* left, int* top, int* width, int* height)
{
    *left = rect->x - frame->left;
    *top = rect->y - frame->top;
    *width = rect->width + frame->left + frame->right;
    *height = rect->height + frame->top + frame->bottom;
}

// Maximized also if it's minimized now and goes back to maximized: on Windows, GLFW says that it isn't maximized
static Settings_WindowStatus get_window_status(GLFWwindow* window)
{
    bool maximized = glfwGetWindowAttrib(window, GLFW_MAXIMIZED);
#ifdef _WIN32
    maximized = maximized || Window_windows_restores_maximized(window);
#endif
    return maximized ? SETTINGS_WINDOW_STATUS_MAXIMIZED : SETTINGS_WINDOW_STATUS_NORMAL;
}

static void save_windows_layout(void)
{
    Settings_Windows* windows = &Settings_current.windows;

    // Before hiding it: on X11 a hidden window has no frame
    update_frame(App_main_window);
    windows->main_status = full_screen ? SETTINGS_WINDOW_STATUS_NORMAL : get_window_status(App_main_window);
    glfwHideWindow(App_main_window);
    save_rect(&main_rect, &main_frame, &windows->main_left, &windows->main_top, &windows->main_width, &windows->main_height);

    if (windows->ui_detached)
    {
        windows->ui_status = get_window_status(App_ui_window);
        update_frame(App_ui_window);
        save_rect(&ui_rect, &ui_frame, &windows->ui_left, &windows->ui_top, &windows->ui_width, &windows->ui_height);
    }
}

static GLFWwindow* create_window(int width, int height, GLFWwindow* share)
{
    GLFWwindow* window = glfwCreateWindow(width, height, WINDOW_TITLE, NULL, share);
    if (window == NULL)
    {
        return NULL;
    }

    glfwSetInputMode(window, GLFW_LOCK_KEY_MODS, GLFW_TRUE);
    glfwSetKeyCallback(window, on_key);
    glfwSetCharCallback(window, on_char);
    glfwSetCursorPosCallback(window, on_mouse_position);
    glfwSetCursorEnterCallback(window, on_mouse_enter);
    glfwSetMouseButtonCallback(window, on_mouse_button);
    glfwSetScrollCallback(window, on_scroll);
    glfwSetWindowFocusCallback(window, on_focus);
    return window;
}

#ifdef __linux__
// On the other systems it's in the exe or in the .app
static void set_window_icons(void)
{
    GLFWimage icon;
    icon.pixels = UI_text_load_image(IDR_ICON, &icon.width, &icon.height);
    if (icon.pixels != NULL)
    {
        glfwSetWindowIcon(App_main_window, 1, &icon);
        glfwSetWindowIcon(App_ui_window, 1, &icon);
        free(icon.pixels);
    }
}
#endif

// Called before showing them, with the size and the position of the settings
static void place_windows(void)
{
    const Settings_Windows* windows = &Settings_current.windows;

    main_frame = get_window_frame(App_main_window);
    ui_frame = get_window_frame(App_ui_window);

    if (!load_rect(App_main_window, &main_rect, windows->main_left, windows->main_top, windows->main_width, windows->main_height))
    {
        // In the middle of the primary monitor
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        int x = 0;
        int y = 0;
        int width = MAIN_WINDOW_DEFAULT_WIDTH;
        int height = MAIN_WINDOW_DEFAULT_HEIGHT;
        if (monitor != NULL)
        {
            float scale = 1.0f;
#ifndef __APPLE__ // Its windows already have the units of 100 %
            glfwGetMonitorContentScale(monitor, &scale, NULL);
#endif

            int area_width;
            int area_height;
            glfwGetMonitorWorkarea(monitor, NULL, NULL, &area_width, &area_height);
            width = min((int)(MAIN_WINDOW_DEFAULT_WIDTH * scale), area_width);
            height = min((int)(MAIN_WINDOW_DEFAULT_HEIGHT * scale), area_height);

            const GLFWvidmode* mode = glfwGetVideoMode(monitor);
            glfwGetMonitorPos(monitor, &x, &y);
            x += (mode->width - width) / 2;
            y += (mode->height - height) / 2;
        }

        main_rect.x = x + main_frame.left;
        main_rect.y = y + main_frame.top;
        main_rect.width = width - main_frame.left - main_frame.right;
        main_rect.height = height - main_frame.top - main_frame.bottom;
    }

    const WindowRect rect = main_rect;
    set_window_rect(App_main_window, &rect);

    // Without a saved position, the system chooses it
    if (load_rect(App_ui_window, &ui_rect, windows->ui_left, windows->ui_top, windows->ui_width, windows->ui_height))
    {
        set_window_rect(App_ui_window, &ui_rect);
    }

    glfwSetWindowCloseCallback(App_main_window, on_main_window_close);
    glfwSetWindowCloseCallback(App_ui_window, on_ui_window_close);

    GLFWwindow* const both[] = { App_main_window, App_ui_window };
    for (size_t i = 0; i < sizeof(both) / sizeof(both[0]); i++)
    {
        glfwSetWindowPosCallback(both[i], on_position);
        glfwSetWindowSizeCallback(both[i], on_size);
        glfwSetFramebufferSizeCallback(both[i], on_framebuffer_size);
        glfwSetWindowContentScaleCallback(both[i], on_content_scale);

        int width;
        int height;
        glfwGetFramebufferSize(both[i], &width, &height);
        on_framebuffer_size(both[i], width, height);

        float scale;
        glfwGetWindowContentScale(both[i], &scale, NULL);
        on_content_scale(both[i], scale, scale);
        update_rect(both[i]);
    }
}

// Stops the emulation and saves the settings. Only the first time: when Windows shuts down it's called before leaving the main loop
static void end_session(void)
{
    if (!session_started)
    {
        return;
    }
    session_started = false;

    Main_stop();

    if (previous_refresh_rate != 0)
    {
        Platform_set_refresh_rate(previous_refresh_rate);
    }

    save_windows_layout();
    settings_failed = !Settings_save();
}

#ifdef _WIN32
static bool is_asked_before_close(void)
{
    return Platform_atomic_load(&ask_before_close) != 0;
}

static void on_shutdown(void)
{
    end_session();
    settings_failed = false; // Nobody could read the message
    glfwSetWindowShouldClose(App_main_window, GLFW_TRUE);
    glfwPostEmptyEvent(); // The main loop doesn't wake up with the message of Windows
}
#endif

static bool create_windows(void)
{
    if (!glfwInit())
    {
        return App_show_error("Error starting GLFW");
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_ALPHA_BITS, 0);
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE); // In full screen, it stays when another window has the focus
    glfwWindowHint(GLFW_WIN32_KEYBOARD_MENU, GLFW_TRUE); // Alt + Space
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE); // The windows keep their apparent size when they change of monitor

    App_main_window = create_window(MAIN_WINDOW_DEFAULT_WIDTH, MAIN_WINDOW_DEFAULT_HEIGHT, NULL);
    if (App_main_window == NULL)
    {
        return App_show_error("Error creating the main window.\nBadZX needs OpenGL 3.3.");
    }

    // It shares the textures: display.c draws the UI in one of them
    App_ui_window = create_window(MAIN_WINDOW_DEFAULT_WIDTH, MAIN_WINDOW_DEFAULT_HEIGHT, App_main_window);
    if (App_ui_window == NULL)
    {
        return App_show_error("Error creating the window of the UI");
    }

    place_windows();

#ifdef _WIN32
    Window_windows_limit_menu(App_main_window);
    Window_windows_limit_menu(App_ui_window);
    Window_windows_set_shutdown_actions(App_main_window, is_asked_before_close, on_shutdown);
#endif

#ifdef __linux__
    set_window_icons();
#endif

#ifdef __APPLE__
    // The picture of a window whose size changed before its first frame is garbled: created again with their final size
    int width;
    int height;
    int ui_width;
    int ui_height;
    glfwGetWindowSize(App_main_window, &width, &height);
    glfwGetWindowSize(App_ui_window, &ui_width, &ui_height);
    glfwDestroyWindow(App_ui_window);
    glfwDestroyWindow(App_main_window);

    App_main_window = create_window(width, height, NULL);
    App_ui_window = App_main_window != NULL ? create_window(ui_width, ui_height, App_main_window) : NULL;
    if (App_ui_window == NULL)
    {
        return App_show_error("Error creating the windows");
    }

    place_windows();

    Window_macos_protect_context(App_main_window);
    Window_macos_protect_context(App_ui_window);
    Window_macos_set_full_screen_action(UI_process_input_full_screen);
    Window_macos_disable_full_screen_button(App_main_window);
    Window_macos_disable_full_screen_button(App_ui_window);
    Window_macos_share_full_screen(App_main_window);
#endif

    return true;
}

static void show_windows(void)
{
    if (Settings_current.display.full_screen)
    {
        update_full_screen();
    }

    glfwShowWindow(App_main_window);

    // Maximized after showing them: Windows doesn't keep the normal position and size of a window maximized while it's hidden
    if (!Settings_current.display.full_screen && Settings_current.windows.main_status == SETTINGS_WINDOW_STATUS_MAXIMIZED)
    {
        glfwMaximizeWindow(App_main_window);
    }

    if (Settings_current.windows.ui_detached)
    {
        glfwShowWindow(App_ui_window);

        if (Settings_current.windows.ui_status == SETTINGS_WINDOW_STATUS_MAXIMIZED)
        {
            glfwMaximizeWindow(App_ui_window);
        }
    }
}

// Called from main (entry.c) once the CPU is known to support AVX2. Never inlined into main, so none of the
// AVX2 code of this function can run before that check.
NO_INLINE int App_main(int argument_count, char** arguments)
{
    #ifdef _CRTDBG_MAP_ALLOC
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
    #endif

    // Hidden option to train the PGO profile: no window, and the settings are neither read nor saved
    if (argument_count == 4 && strcmp(arguments[1], PGO_TRAIN_OPTION) == 0)
    {
        return Pgo_train_run(arguments[2], arguments[3]);
    }

    // Hidden option, the rest is as usual
    if ((argument_count == 2 || argument_count == 3) && strcmp(arguments[1], MEASURE_OPTION) == 0)
    {
        Measure_start(argument_count == 3 ? atoi(arguments[2]) : 0);
    }

    if ((argument_count == 2 || argument_count == 3) && strcmp(arguments[1], DEBUG_SERVER_OPTION) == 0)
    {
        Debug_server_set_port(argument_count == 3 ? atoi(arguments[2]) : 0);
    }

    int exit_code = 1;

    Platform_keep_awake(true);

    Paths_init();
    Settings_init();

    if (create_windows())
    {
        find_refresh_rates();

        if (Main_init())
        {
            show_windows();

            if (Main_start())
            {
                session_started = true;

                while (!glfwWindowShouldClose(App_main_window))
                {
                    if (Game_controller_poll())
                    {
                        glfwWaitEventsTimeout(CONTROLLER_POLL_SECONDS);
                    }
                    else
                    {
                        glfwWaitEvents();
                    }

                    process_requests();
                }

                end_session();

                exit_code = 0;
            }
        }

        Main_clean_up();
        Measure_end();
        free(replace_copied_text(NULL));
    }

    glfwTerminate();

    // Without the window, so that it doesn't seem to be hung
    if (settings_failed)
    {
        char message[PATHS_SIZE + 64];
        snprintf(message, sizeof(message), "The settings could not be saved:\n%s", Paths_settings);
        App_show_error(message);
    }

    Paths_clean_up();

    Platform_keep_awake(false);

    return exit_code;
}
#pragma endregion

void App_close(void)
{
    add_request(REQUEST_CLOSE);
}

void App_set_ask_before_close(bool ask)
{
    Platform_atomic_store(&ask_before_close, ask);
}

bool App_take_close_question(void)
{
    return Platform_atomic_exchange(&close_question, false) != 0;
}

void App_update_full_screen(void)
{
    add_request(REQUEST_FULL_SCREEN);
}

void App_toggle_detach_ui(void)
{
    Settings_current.windows.ui_detached = !Settings_current.windows.ui_detached;

    if (!Settings_current.windows.ui_detached)
    {
        Display_set_viewport(Display_viewport_width, Display_viewport_height);
    }

    add_request(REQUEST_UI_DETACH);
}

void App_capture_mouse(bool capture)
{
    Platform_atomic_store(&mouse_captured, capture);
    add_request(REQUEST_MOUSE);
}

bool App_is_mouse_captured(void)
{
    return Platform_atomic_load(&mouse_captured) != 0;
}

void App_update_ui_scale(void)
{
    add_request(REQUEST_UI_SCALE);
}

void App_set_refresh_rate(int refresh_rate, bool change_back)
{
    Platform_atomic_store(&requested_refresh_rate, refresh_rate);
    Platform_atomic_store(&change_refresh_rate_back, change_back);
    add_request(REQUEST_RATE);
}

void App_copy_text(const char* text, size_t length)
{
    char* copy = string_copy_n(text, length);
    if (copy != NULL)
    {
        free(replace_copied_text(copy));
        add_request(REQUEST_COPY);
    }
}

void App_paste_text(void)
{
    add_request(REQUEST_PASTE);
}

bool App_show_error(const char* message)
{
    Platform_show_error(message);
    return false;
}
