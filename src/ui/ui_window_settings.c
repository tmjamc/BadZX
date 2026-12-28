#include "ui_window_settings.h"

#include <stddef.h>
#include <stdio.h>
#include <math.h>
#include "compiler.h"
#include "ui_theme.h"
#include "ui_button.h"
#include "ui_list.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_focus.h"
#include "ui_settings_model.h"
#include "ui_settings_display.h"
#include "ui_settings_quirks.h"
#include "ui_settings_window.h"
#include "ui_settings_joystick.h"
#include "ui_settings_shortcuts.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAGE_COUNT       6
#define PAGE_LIST_WIDTH  140.0f
#define DEFAULTS_WIDTH   128.0f

// To add a page: its UI_SettingsPage here and its name in page_names
static UI_SettingsPage* const pages[PAGE_COUNT] = { &UI_settings_model, &UI_settings_display, &UI_settings_quirks, &UI_settings_window, &UI_settings_joystick, &UI_settings_shortcuts };
static const char* page_names[PAGE_COUNT];

static void page_list_click(void);

static UI_List page_list =
{
    NULL, PAGE_LIST_WIDTH, 0.0f, UI_LIST_SHOW_SELECTION, PAGE_COUNT, page_names, NULL, 0, page_list_click
};

static void show_page(void)
{
    const UI_SettingsPage* page = pages[page_list.selected_index];
    if (page->show != NULL)
    {
        page->show();
    }
}

static void page_list_click(void)
{
    // Without the mark, the keys go to the default control of the new page, if it has one
    if (!UI_window_settings.focus_visible)
    {
        UI_focus_reset(&UI_window_settings);
    }

    show_page();
}

static void button_defaults_click(void)
{
    pages[page_list.selected_index]->set_defaults();
}

void UI_window_settings_accept(void)
{
    UI_window_close(&UI_window_settings, true);

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        pages[i]->apply();
    }
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_settings, true);
}

void UI_window_settings_render_slider(const UI_Window* window, const char* text, UI_Slider* slider, bool disabled, float x, float y)
{
    UI_text_render(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += UI_WINDOW_SETTINGS_LABEL_WIDTH;
    slider->flags = (uint16_t)(disabled ? UI_SLIDER_DISABLED : 0);
    UI_slider_render(window, slider, &x, &y);

    char buffer[3];
    sprintf(buffer, "%d", disabled ? 0 : (int)roundf(slider->value));
    const float* text_color = disabled ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
    UI_text_render(buffer, x + 22.0f - UI_text_width(buffer), y, text_color);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float top_y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float page_x = left_x + PAGE_LIST_WIDTH + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float buttons_y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->BUTTON_HEIGHT;

    float x = left_x;
    float y = top_y;
    page_list.height = buttons_y + UI_theme_current->BUTTON_HEIGHT - top_y;
    UI_list_render(window, &page_list, &x, &y);

    const UI_SettingsPage* page = pages[page_list.selected_index];
    page->render(window, page_x, top_y);

    x = page_x;
    y = buttons_y;
    if (page->set_defaults != NULL)
    {
        UI_button_render(window, &(UI_Button){ "Reset to defaults", DEFAULTS_WIDTH, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_defaults_click }, &x, &y);
        x += UI_theme_current->CONTROLS_MARGIN;
    }

    if (page->render_buttons != NULL)
    {
        page->render_buttons(window, x, y);
    }

    x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - UI_theme_current->CONTROLS_MARGIN - 160.0f;
    y = buttons_y;
    UI_button_render(window, &(UI_Button){ "OK", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, UI_window_settings_accept }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    UI_button_render(window, &(UI_Button){ "Cancel", 80.0f, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_settings =
{
    "Settings", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = UI_window_settings_accept
};

void UI_window_settings_update_size(void)
{
    float width = 0.0f;
    float height = 0.0f;
    for (int i = 0; i < PAGE_COUNT; i++)
    {
        width = max(width, pages[i]->width);
        height = max(height, pages[i]->height);
    }

    UI_window_settings.width = PAGE_LIST_WIDTH + width + UI_theme_current->WINDOW_CLIENT_PADDING * 3.0f;
    UI_window_settings.height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + height + UI_theme_current->BUTTON_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING * 3.0f;
}

void UI_window_settings_open(const UI_SettingsPage* page)
{
    if (UI_modal_count)
    {
        return;
    }

    for (int i = 0; i < PAGE_COUNT; i++)
    {
        page_names[i] = pages[i]->name;
        pages[i]->load();
        if (pages[i] == page)
        {
            page_list.selected_index = i;
        }
    }

    UI_window_settings_update_size();
    UI_window_settings.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_settings);
    show_page();
}
