#ifndef UI_WINDOW_SETTINGS_H
#define UI_WINDOW_SETTINGS_H

#include <stdbool.h>
#include "ui_window.h"
#include "ui_slider.h"

#define UI_WINDOW_SETTINGS_LABEL_WIDTH 162.0f // Of the text at the left of a slider or a dropdown

// A page of the settings window. It keeps the changes until apply, which is called for all the pages at once
typedef struct
{
    const char* name; // In the list at the left
    float width;      // The window has room for the largest page
    float height;
    void(*load)(void); // When the window opens, from Settings_current
    void(*show)(void); // When the page is chosen, or NULL
    void(*render)(const UI_Window* window, float x, float y);
    void(*render_buttons)(const UI_Window* window, float x, float y); // At the left of OK, after "Reset to defaults" if the page has it, or NULL
    void(*set_defaults)(void); // Or NULL
    void(*apply)(void); // With the window already closed, as it can open another one
} UI_SettingsPage;

extern UI_Window UI_window_settings;

void UI_window_settings_open(const UI_SettingsPage* page); // NULL for the last page that was shown
void UI_window_settings_accept(void); // As OK
void UI_window_settings_update_size(void); // After a page changes its size

// For the pages: a slider with its text and its value. Disabled it shows 0 but keeps its value
void UI_window_settings_render_slider(const UI_Window* window, const char* text, UI_Slider* slider, bool disabled, float x, float y);

#endif
