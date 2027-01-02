#ifndef UI_WINDOW_H
#define UI_WINDOW_H

#include <stdint.h>
#include <stdbool.h>
#include "settings.h"

#define UI_WINDOW_NO_TITLE_BAR         0x0001
#define UI_WINDOW_FIXED_SIZE           0x0002
#define UI_WINDOW_FIXED_POSITION       0x0004
#define UI_WINDOW_POPUP                0x0008 // Modal, but it doesn't darken the screen nor pause the emulation
#define UI_WINDOW_PINNED               0x0010
#define UI_WINDOW_FIXED_CENTER_X       0x0020
#define UI_WINDOW_FIXED_CENTER_Y       0x0040
#define UI_WINDOW_INITIAL_CENTER_X     0x0080
#define UI_WINDOW_INITIAL_CENTER_Y     0x0100
#define UI_WINDOW_ARROWS_MOVE_FOCUS    0x0200 // Like TAB, in a menu
#define UI_WINDOW_LIST_KEYS            0x0400 // on_key also receives, while editing text, the keys that move in a list and TAB
#define UI_WINDOW_LIST_ARROWS          0x0800 // The same without TAB
#define UI_WINDOW_ALL_KEYS             0x1000 // on_key receives all the keys but ESC, with UI_key_modifiers
#define UI_WINDOW_STAY_ON_TOP          0x2000
#define UI_WINDOW_CLOSE_MODAL_ON_CLICK 0x4000
#define UI_WINDOW_MODAL                0x8000

typedef struct UI_Window
{
    const char* title;
    float x;
    float y;
    float width;
    float height;
    uint16_t flags;
    void(*render)(struct UI_Window* window);
    void(*on_close)(void);
    float min_width;
    float min_height;
    float max_width;
    float max_height;
    void(*on_accept)(void); // Action of the RETURN key in modal windows
    void(*on_key)(uint8_t key); // Other keys pressed in modal windows, except while editing text
    void(*on_char)(uint32_t c); // Unicode characters typed in modal windows, except while editing text
    int focus; // Number of the control with the focus, or 0 (see ui_focus.h)
    bool focus_visible;
    struct UI_Window* menu; // Of a submenu: the one that opened it, which also receives the mouse
} UI_Window;

// The size of a window with a message and a row of buttons, which fits both up to the width of the viewport
void UI_window_fit_message(UI_Window* window, const char* message, float buttons_width);
bool UI_window_render(UI_Window* window);

// Sets the saved position, size and pin of a window, keeping the size within its limits. Returns false if nothing was saved
// (all zero), so the caller can set its default position.
bool UI_window_restore_layout(UI_Window* window, const Settings_WindowLayout* layout);
void UI_window_save_layout(const UI_Window* window, Settings_WindowLayout* layout);

#endif
