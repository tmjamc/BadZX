#ifndef UI_FOCUS_H
#define UI_FOCUS_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

// The keyboard focus of the latest modal window. Its controls are numbered in the order they are drawn, also the disabled ones, and
// window->focus is the number of the one that receives the keys. The mark of the focus is only shown after pressing TAB, or an arrow in a menu.

#define UI_FOCUS_CONTROLS_MAX 64

typedef struct
{
    bool enabled;
    bool is_default;           // It has the focus until TAB is pressed
    bool is_text;              // sender is an UI_Edit, that is edited while it has the mark
    bool return_presses;       // Like SPACE. Otherwise RETURN accepts the window
    void* sender;              // UI_hover_sender for the actions
    void(*press)(void);        // Action of SPACE, or NULL
    void(*key)(uint8_t key);   // Action of the other keys, or NULL
} UI_FocusControl;

void UI_focus_begin(UI_Window* window); // Before drawing the latest modal window. NULL if there is none
int UI_focus_next_number(const UI_Window* parent_window); // The one that UI_focus_add gives to the next control, or 0 if the window has no focus
bool UI_focus_is_next_marked(const UI_Window* parent_window); // If the next control has the mark, to draw it in another way
void UI_focus_add(const UI_Window* parent_window, const UI_FocusControl* control, float x, float y, float width, float height); // After drawing the control
void UI_focus_reset(UI_Window* window); // The default control has the focus again, without the mark

// They return true if the key was used
bool UI_focus_return(const UI_Window* window);
bool UI_focus_key(UI_Window* window, uint8_t key, bool repeat, bool shift);

#endif
