#include "ui_window_confirm.h"

#include <stdio.h>
#include <string.h>
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TITLE_SIZE        64
#define MESSAGE_SIZE      1024
#define BUTTON_TEXT_SIZE  32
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

// All the buttons have the width of the longest text.
static void update_size(void)
{
    const float button_padding = UI_theme_current->BUTTON_LEFT_PADDING * 2.0f;

    button_width = MIN_BUTTON_WIDTH;
    button_width = max(button_width, UI_text_width(accept_text) + button_padding);
    button_width = max(button_width, UI_text_width(other_text) + button_padding);
    button_width = max(button_width, UI_text_width(cancel_text) + button_padding);

    const int button_count = other_text[0] ? 3 : 2;
    const float buttons_width = button_width * (float)button_count + UI_theme_current->CONTROLS_MARGIN * (float)(button_count - 1);
    UI_window_fit_message(&UI_window_confirm, message, buttons_width);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float x = window->x + padding;
    const float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding;

    UI_text_render(message, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);

    UI_Button buttons[3];
    int count = 0;
    buttons[count++] = (UI_Button){ .text = accept_text, .width = button_width, .click = button_accept_click };
    if (other_text[0])
    {
        buttons[count++] = (UI_Button){ .text = other_text, .width = button_width, .click = button_other_click };
    }
    buttons[count++] = (UI_Button){ .text = cancel_text, .width = button_width, .click = button_cancel_click };
    UI_button_row_render_right(window, buttons, count);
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
