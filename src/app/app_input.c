#include "app_internal.h"

#include <stdint.h>
#include <string.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "app.h"
#include "settings.h"
#include "platform.h"
#include "keyboard.h"
#include "kempston_mouse.h"
#include "ui_main.h"
#ifdef __APPLE__
#include "window_macos.h"
#endif

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WHEEL_UNITS     120 // Of the UI, for each step of the wheel
#define CAPS_LOCK_TICKS (PLATFORM_TICKS_PER_SECOND * 60 / 1000) // Three frames

typedef struct
{
    int key;
    uint8_t code;
} KeyCode;

bool App_cursor_outside_client = false;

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

static Platform_Atomic mouse_captured; // What was asked for
static bool pointer_captured = false; // What the window has
static int captured_x; // The last position sent, in pixels
static int captured_y;

static uint8_t held_codes[GLFW_KEY_LAST + 1]; // The code sent when each key was pressed, 0 if it's not pressed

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

// What has moved since the last time, in pixels. GLFW doesn't move the pointer while it's captured, and its position has no limits
static void send_mouse_movement(double x, double y)
{
    const float pixels = App_get_pixels_per_unit(App_main_window);
    const int pixel_x = (int)(x * pixels);
    const int pixel_y = (int)(y * pixels);
    UI_process_input_spectrum_mouse_move(pixel_x - captured_x, pixel_y - captured_y);
    captured_x = pixel_x;
    captured_y = pixel_y;
}

static void show_pointer(GLFWwindow* window)
{
#ifdef __APPLE__
    const bool was_hidden = glfwGetInputMode(window, GLFW_CURSOR) != GLFW_CURSOR_NORMAL;
#endif

    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

#ifdef __APPLE__
    if (was_hidden)
    {
        Window_macos_update_pointer(window);
    }
#endif
}

// macOS doesn't hide it over a window without the focus, and there would be two
static bool can_hide_pointer(GLFWwindow* window)
{
#ifdef __APPLE__
    return glfwGetWindowAttrib(window, GLFW_FOCUSED);
#else
    (void)window;
    return true;
#endif
}

static void leave_client_area(GLFWwindow* window)
{
    show_pointer(window);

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
        show_pointer(window);
        return;
    }

    const float pixels = App_get_pixels_per_unit(window);
    UI_process_input_mouse_position((int)(x * pixels), (int)(y * pixels));

    int width;
    int height;
    glfwGetWindowSize(window, &width, &height);

    if (x >= 0.0 && x <= width && y >= 0.0 && y <= height && can_hide_pointer(window))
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
    else if (window == App_main_window)
    {
        UI_process_input_screen_click((uint8_t)button);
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
        App_add_request(REQUEST_FULL_SCREEN);
    }

    if (!focused && window == App_main_window)
    {
        App_update_mouse_capture();
    }

    if (!focused && has_ui(window))
    {
        leave_client_area(window);
    }
}

// The pixels of each unit of the size of a window and of the positions in it. They are the same but on the Retina screens of macOS
float App_get_pixels_per_unit(GLFWwindow* window)
{
    int width;
    int pixels;
    glfwGetWindowSize(window, &width, NULL);
    glfwGetFramebufferSize(window, &pixels, NULL);
    return width > 0 && pixels > 0 ? (float)pixels / width : 1.0f;
}

void App_update_mouse_capture(void)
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

        const float pixels = App_get_pixels_per_unit(App_main_window);
        captured_x = (int)(x * pixels);
        captured_y = (int)(y * pixels);
    }
    else if (focused)
    {
        on_mouse_position(App_main_window, x, y);
    }
}

void App_capture_mouse(bool capture)
{
    Platform_atomic_store(&mouse_captured, capture);
    App_add_request(REQUEST_MOUSE);
}

bool App_is_mouse_captured(void)
{
    return Platform_atomic_load(&mouse_captured) != 0;
}
#pragma endregion

// Only the first one
static void on_drop(GLFWwindow* window, int count, const char** paths)
{
    if (count > 0)
    {
        glfwFocusWindow(window); // The keys go on going to the file manager without it
        UI_process_input_open_file(paths[0]);
    }
}

void App_set_input_callbacks(GLFWwindow* window)
{
    glfwSetKeyCallback(window, on_key);
    glfwSetCharCallback(window, on_char);
    glfwSetCursorPosCallback(window, on_mouse_position);
    glfwSetCursorEnterCallback(window, on_mouse_enter);
    glfwSetMouseButtonCallback(window, on_mouse_button);
    glfwSetScrollCallback(window, on_scroll);
    glfwSetWindowFocusCallback(window, on_focus);
    glfwSetDropCallback(window, on_drop);
}
