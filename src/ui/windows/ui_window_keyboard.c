#include "ui_window_keyboard.h"

#include "keyboard.h"
#include "settings.h"
#include "texture_atlas.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_rect.h"
#include "ui_button.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The keyboard picture in the texture atlas
#define IMAGE_X           ((float)ATLAS_KEYBOARD_X)
#define IMAGE_Y           ((float)ATLAS_KEYBOARD_Y)
#define IMAGE_WIDTH       ((float)ATLAS_KEYBOARD_WIDTH)
#define IMAGE_HEIGHT      ((float)ATLAS_KEYBOARD_HEIGHT)

#define KEY_MARGIN        0.0f   // Around the face of a key, which the rectangles of KEYS measure
#define KEY_CORNER_RADIUS 4.0f
#define KEY_COUNT         ((int)(sizeof(KEYS) / sizeof(KEYS[0])))
#define NO_KEY            -1
#define WINDOW_WIDTH      (IMAGE_WIDTH)
#define WINDOW_HEIGHT     (UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + IMAGE_HEIGHT)

typedef struct
{
    uint8_t virtual_key;
    float x;
    float y;
    float width;
    float height;
} Key;

// The faces of the keys in the picture, row by row
static const Key KEYS[] =
{
    { '1', 16.0f, 48.0f, 66.0f, 50.0f }, { '2', 111.0f, 48.0f, 66.0f, 50.0f }, { '3', 206.0f, 48.0f, 66.0f, 50.0f },
    { '4', 301.0f, 48.0f, 66.0f, 50.0f }, { '5', 396.0f, 48.0f, 66.0f, 50.0f }, { '6', 491.0f, 48.0f, 66.0f, 50.0f },
    { '7', 586.0f, 48.0f, 66.0f, 50.0f }, { '8', 681.0f, 48.0f, 66.0f, 50.0f }, { '9', 776.0f, 48.0f, 66.0f, 50.0f },
    { '0', 871.0f, 48.0f, 66.0f, 50.0f },

    { 'Q', 64.0f, 143.0f, 66.0f, 50.0f }, { 'W', 159.0f, 143.0f, 66.0f, 50.0f }, { 'E', 254.0f, 143.0f, 66.0f, 50.0f },
    { 'R', 349.0f, 143.0f, 66.0f, 50.0f }, { 'T', 444.0f, 143.0f, 66.0f, 50.0f }, { 'Y', 539.0f, 143.0f, 66.0f, 50.0f },
    { 'U', 634.0f, 143.0f, 66.0f, 50.0f }, { 'I', 729.0f, 143.0f, 66.0f, 50.0f }, { 'O', 824.0f, 143.0f, 66.0f, 50.0f },
    { 'P', 919.0f, 143.0f, 66.0f, 50.0f },

    { 'A', 87.0f, 238.0f, 66.0f, 50.0f }, { 'S', 182.0f, 238.0f, 66.0f, 50.0f }, { 'D', 277.0f, 238.0f, 66.0f, 50.0f },
    { 'F', 372.0f, 238.0f, 66.0f, 50.0f }, { 'G', 467.0f, 238.0f, 66.0f, 50.0f }, { 'H', 562.0f, 238.0f, 66.0f, 50.0f },
    { 'J', 657.0f, 238.0f, 66.0f, 50.0f }, { 'K', 752.0f, 238.0f, 66.0f, 50.0f }, { 'L', 847.0f, 238.0f, 66.0f, 50.0f },
    { KEYBOARD_KEY_RETURN, 942.0f, 238.0f, 66.0f, 50.0f },

    { KEYBOARD_KEY_SHIFT, 16.0f, 333.0f, 90.0f, 50.0f }, { 'Z', 135.0f, 333.0f, 66.0f, 50.0f }, { 'X', 230.0f, 333.0f, 66.0f, 50.0f },
    { 'C', 325.0f, 333.0f, 66.0f, 50.0f }, { 'V', 420.0f, 333.0f, 66.0f, 50.0f }, { 'B', 515.0f, 333.0f, 66.0f, 50.0f },
    { 'N', 610.0f, 333.0f, 66.0f, 50.0f }, { 'M', 705.0f, 333.0f, 66.0f, 50.0f }, { KEYBOARD_KEY_CONTROL, 800.0f, 333.0f, 66.0f, 50.0f },
    { KEYBOARD_KEY_SPACE, 895.0f, 333.0f, 113.0f, 50.0f },
};

static const float PRESSED_KEY_COLOR[4] = { 1.0f, 1.0f, 1.0f, 0.25f };
static const float HOVER_KEY_COLOR[4]   = { 1.0f, 1.0f, 1.0f, 0.15f };

static int hovered_key = NO_KEY;   // The key under the mouse in the last frame, the one a click presses
static int held_key = NO_KEY;      // The key held with the mouse button
static bool caps_shift_latched;
static bool symbol_shift_latched;

static void update_virtual_keys(void)
{
    Keyboard_virtual_key_pressed[KEYBOARD_KEY_SHIFT] = caps_shift_latched;
    Keyboard_virtual_key_pressed[KEYBOARD_KEY_CONTROL] = symbol_shift_latched;

    for (int i = 0; i < KEY_COUNT; i++)
    {
        if (KEYS[i].virtual_key != KEYBOARD_KEY_SHIFT && KEYS[i].virtual_key != KEYBOARD_KEY_CONTROL)
        {
            Keyboard_virtual_key_pressed[KEYS[i].virtual_key] = false;
        }
    }

    if (held_key != NO_KEY)
    {
        Keyboard_virtual_key_pressed[KEYS[held_key].virtual_key] = true;
    }
}

static void release_keys(void)
{
    held_key = NO_KEY;
    caps_shift_latched = false;
    symbol_shift_latched = false;
    update_virtual_keys();
}

// Releases the key held with the mouse. The shifts stay latched, except after both were pressed together (the extended mode)
static void release_held_key(void)
{
    const uint8_t virtual_key = KEYS[held_key].virtual_key;

    if (virtual_key == KEYBOARD_KEY_SHIFT || virtual_key == KEYBOARD_KEY_CONTROL)
    {
        caps_shift_latched = false;
        symbol_shift_latched = false;
    }

    held_key = NO_KEY;
    update_virtual_keys();
}

static void on_close(void)
{
    release_keys();
    UI_window_save_layout(&UI_window_keyboard, &Settings_current.windows.keyboard);
}

// CAPS SHIFT and SYMBOL SHIFT stay pressed while the other keys are typed, until they are clicked again. A shift clicked while the other
// one is latched is held with the mouse, and then both are released: the Spectrum sees both together and enters the extended mode.
static void key_click(void)
{
    if (hovered_key == NO_KEY)
    {
        return;
    }

    const uint8_t virtual_key = KEYS[hovered_key].virtual_key;

    if (virtual_key == KEYBOARD_KEY_SHIFT && !symbol_shift_latched)
    {
        caps_shift_latched = !caps_shift_latched;
    }
    else if (virtual_key == KEYBOARD_KEY_CONTROL && !caps_shift_latched)
    {
        symbol_shift_latched = !symbol_shift_latched;
    }
    else
    {
        held_key = hovered_key;
    }

    update_virtual_keys();
}

static bool is_key_down(int key)
{
    const uint8_t virtual_key = KEYS[key].virtual_key;

    return key == held_key || (virtual_key == KEYBOARD_KEY_SHIFT && caps_shift_latched) || (virtual_key == KEYBOARD_KEY_CONTROL && symbol_shift_latched);
}

static void render(UI_Window* window)
{
    // The key is released with the mouse button, also outside the window
    if (held_key != NO_KEY && !UI_mouse_button_pressed[0])
    {
        release_held_key();
    }

    if (!UI_window_render(window))
    {
        return;
    }

    const float image_x = window->x;
    const float image_y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT;

    UI_text_render_image(IMAGE_X, IMAGE_Y, IMAGE_WIDTH, IMAGE_HEIGHT, image_x, image_y, UI_THEME_COLOR_WHITE);

    hovered_key = NO_KEY;

    for (int i = 0; i < KEY_COUNT; i++)
    {
        float x = image_x + KEYS[i].x - KEY_MARGIN;
        float y = image_y + KEYS[i].y - KEY_MARGIN;
        const float width = KEYS[i].width + KEY_MARGIN * 2.0f;
        const float height = KEYS[i].height + KEY_MARGIN * 2.0f;

        if (UI_button_render(window, &(UI_Button){ NULL, width, height, UI_BUTTON_INVISIBLE, key_click }, &x, &y))
        {
            hovered_key = i;
        }

        if (is_key_down(i) || hovered_key == i)
        {
            const float* color = is_key_down(i) ? PRESSED_KEY_COLOR : HOVER_KEY_COLOR;
            UI_rect_fill(image_x + KEYS[i].x - KEY_MARGIN, image_y + KEYS[i].y - KEY_MARGIN, width, height, KEY_CORNER_RADIUS, color);
        }
    }
}

UI_Window UI_window_keyboard =
{
    "Keyboard", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_FIXED_SIZE,
    render, on_close
};

void UI_window_keyboard_open(void)
{
    if (!UI_window_restore_layout(&UI_window_keyboard, &Settings_current.windows.keyboard))
    {
        UI_window_keyboard.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    }

    // The size of the picture, whatever was saved
    UI_window_keyboard.width = WINDOW_WIDTH;
    UI_window_keyboard.height = WINDOW_HEIGHT;

    UI_window_open(&UI_window_keyboard);
}
