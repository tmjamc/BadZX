#ifndef UI_WINDOW_H
#define UI_WINDOW_H

#include <stdint.h>
#include <stdbool.h>

#define UI_WINDOW_NO_TITLE_BAR         0x0001
#define UI_WINDOW_FIXED_SIZE           0x0002
#define UI_WINDOW_FIXED_POSITION       0x0004
#define UI_WINDOW_POPUP                0x0008
#define UI_WINDOW_PINNED               0x0010
#define UI_WINDOW_FIXED_CENTER_X       0x0020
#define UI_WINDOW_FIXED_CENTER_Y       0x0040
#define UI_WINDOW_INITIAL_CENTER_X     0x0080
#define UI_WINDOW_INITIAL_CENTER_Y     0x0100
#define UI_WINDOW_STAY_ON_TOP          0x2000
#define UI_WINDOW_CLOSE_MODAL_ON_CLICK 0x4000
#define UI_WINDOW_MODAL                0x8000

typedef struct UI_Window
{
    char* title;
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
    void(*on_char)(char c); // Characters typed in modal windows, except while editing text
} UI_Window;

bool UI_window_render(UI_Window* window);

#endif
