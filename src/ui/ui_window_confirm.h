#ifndef UI_WINDOW_CONFIRM_H
#define UI_WINDOW_CONFIRM_H

#include "ui_window.h"

extern UI_Window UI_window_confirm;

// Asks the user to confirm an action, in a modal window over the others. The texts are copied. on_accept is only called if the user
// chooses the accept button (also with RETURN); the cancel button and ESC just close the window. The message can have several lines
// and icons (e.g. UI_TEXT_ICON_WARNING " The file exists.").
void UI_window_confirm_show(const char* title, const char* message, const char* accept_text, const char* cancel_text, void(*on_accept)(void));
// The same with another action between both: on_other is called if the user chooses it
void UI_window_confirm_show_choice(const char* title, const char* message, const char* accept_text, const char* other_text, const char* cancel_text,
    void(*on_accept)(void), void(*on_other)(void));

#endif
