#include "ui_window_confirm.h"

#include <stdio.h>
#include <string.h>
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TITLE_SIZE        64
#define MESSAGE_SIZE      1024
#define BUTTON_TEXT_SIZE  32
#define MIN_WIDTH         360.0f
#define VIEWPORT_MARGIN   20.0f
#define MIN_BUTTON_WIDTH  100.0f

static char title[TITLE_SIZE];
static char message[MESSAGE_SIZE];
static char accept_text[BUTTON_TEXT_SIZE];
static char other_text[BUTTON_TEXT_SIZE]; // Empty with only two buttons
static char cancel_text[BUTTON_TEXT_SIZE];
static float button_width;
static void(*accept_callback)(void);
static void(*other_callback)(void);

static void button_accept_click(void)
{
    UI_window_close(&UI_window_confirm, true);

    if (accept_callback != NULL)
    {
        accept_callback();
    }
}

static void button_other_click(void)
{
    UI_window_close(&UI_window_confirm, true);

    if (other_callback != NULL)
    {
        other_callback();
    }
}

static void button_cancel_click(void)
{
    UI_window_close(&UI_window_confirm, true);
}

static int button_count(void)
{
    return other_text[0] ? 3 : 2;
}

// With the margins between them
static float buttons_total_width(void)
{
    return button_width * (float)button_count() + UI_theme_current->CONTROLS_MARGIN * (float)(button_count() - 1);
}

// The window fits the text and the buttons, up to the size of the viewport. All the buttons have the width of the longest text.
static void update_size(void)
{
    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float button_padding = UI_theme_current->BUTTON_LEFT_PADDING * 2.0f;

    button_width = MIN_BUTTON_WIDTH;
    button_width = max(button_width, UI_text_width(accept_text) + button_padding);
    button_width = max(button_width, UI_text_width(other_text) + button_padding);
    button_width = max(button_width, UI_text_width(cancel_text) + button_padding);

    const float text_width = UI_text_width(message) + padding * 2.0f;
    const float buttons_width = buttons_total_width() + padding * 2.0f;
    const float width = text_width > buttons_width ? text_width : buttons_width;
    const float max_width = UI_viewport_width - VIEWPORT_MARGIN * 2.0f;

    UI_window_confirm.width = width < MIN_WIDTH ? MIN_WIDTH : (width > max_width ? max_width : width);
    UI_window_confirm.height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding + UI_text_line_height() * (float)(1 + string_count_char_occurrences(message, '\n')) +
        padding + UI_theme_current->BUTTON_HEIGHT + padding;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = window->x + padding;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding;

    UI_text_render(message, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x = window->x + window->width - padding - buttons_total_width();
    y = window->y + window->height - padding - UI_theme_current->BUTTON_HEIGHT;
    UI_button_render(window, &(UI_Button){ accept_text, button_width, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_accept_click }, &x, &y);
    x += UI_theme_current->CONTROLS_MARGIN;
    if (other_text[0])
    {
        UI_button_render(window, &(UI_Button){ other_text, button_width, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_other_click }, &x, &y);
        x += UI_theme_current->CONTROLS_MARGIN;
    }
    UI_button_render(window, &(UI_Button){ cancel_text, button_width, UI_theme_current->BUTTON_HEIGHT, UI_BUTTON_TEXT_CENTER, button_cancel_click }, &x, &y);
}

UI_Window UI_window_confirm =
{
    title, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = button_accept_click
};

void UI_window_confirm_show(const char* window_title, const char* text, const char* accept, const char* cancel, void(*on_accept)(void))
{
    UI_window_confirm_show_choice(window_title, text, accept, NULL, cancel, on_accept, NULL);
}

void UI_window_confirm_show_choice(const char* window_title, const char* text, const char* accept, const char* other, const char* cancel,
    void(*on_accept)(void), void(*on_other)(void))
{
    snprintf(title, sizeof(title), "%s", window_title != NULL ? window_title : "Confirm");
    snprintf(message, sizeof(message), "%s", text != NULL ? text : "");
    snprintf(accept_text, sizeof(accept_text), "%s", accept != NULL ? accept : "OK");
    snprintf(other_text, sizeof(other_text), "%s", other != NULL ? other : "");
    snprintf(cancel_text, sizeof(cancel_text), "%s", cancel != NULL ? cancel : "Cancel");
    accept_callback = on_accept;
    other_callback = on_other;

    update_size();

    UI_window_confirm.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_confirm);
}
