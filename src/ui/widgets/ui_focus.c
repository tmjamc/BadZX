#include "ui_focus.h"

#include <stddef.h>
#include "ui_main.h"
#include "ui_rect.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The controls of the last frame, as the keys are processed before drawing the next one
static UI_Window* focus_window = NULL;
static UI_FocusControl controls[UI_FOCUS_CONTROLS_MAX];
static int control_count = 0;

// With the mark in a control that isn't a text
static bool is_mark_visible(const UI_Window* window)
{
    return window->focus_visible && UI_active_editor == NULL;
}

static void edit_text(const UI_FocusControl* control)
{
    UI_active_editor = (UI_Edit*)control->sender;
    UI_edit_select_all(UI_active_editor);
}

// The control with the focus, or NULL. A window opened after the last frame has no controls yet
static const UI_FocusControl* get_control(const UI_Window* window)
{
    return window == focus_window && window->focus > 0 && window->focus <= control_count ? &controls[window->focus - 1] : NULL;
}

static void run(const UI_FocusControl* control, uint8_t key)
{
    void* hover_sender = UI_hover_sender;
    UI_hover_sender = control->sender;

    if (key == KEYBOARD_KEY_SPACE || key == KEYBOARD_KEY_RETURN)
    {
        control->press();
    }
    else
    {
        control->key(key);
    }

    UI_hover_sender = hover_sender;
}

static void move_focus(UI_Window* window, bool backwards)
{
    // From the text being edited, also if the edition started with the mouse
    for (int i = 0; UI_active_editor != NULL && i < control_count; i++)
    {
        if (controls[i].sender == UI_active_editor)
        {
            window->focus = i + 1;
        }
    }
    UI_active_editor = NULL;

    // Without focus, from the first one or the last one
    int number = backwards && window->focus == 0 ? 1 : window->focus;
    for (int i = 0; i < control_count; i++)
    {
        number = backwards ? (number <= 1 ? control_count : number - 1) : (number >= control_count ? 1 : number + 1);
        if (controls[number - 1].enabled)
        {
            window->focus = number;
            window->focus_visible = true;
            if (controls[number - 1].is_text)
            {
                edit_text(&controls[number - 1]);
            }
            return;
        }
    }
}

static bool menu_key(UI_Window* window, uint8_t key)
{
    if (key == KEYBOARD_KEY_HOME || key == KEYBOARD_KEY_END)
    {
        window->focus = 0;
    }
    else if (key != KEYBOARD_KEY_UP && key != KEYBOARD_KEY_DOWN)
    {
        return false;
    }

    move_focus(window, key == KEYBOARD_KEY_UP || key == KEYBOARD_KEY_END);
    return true;
}

void UI_focus_begin(UI_Window* window)
{
    focus_window = window;
    control_count = 0;
}

int UI_focus_next_number(const UI_Window* parent_window)
{
    return focus_window != NULL && parent_window == focus_window && control_count < UI_FOCUS_CONTROLS_MAX ? control_count + 1 : 0;
}

bool UI_focus_is_next_marked(const UI_Window* parent_window)
{
    const int number = UI_focus_next_number(parent_window);
    return number > 0 && focus_window->focus == number && is_mark_visible(focus_window);
}

void UI_focus_add(const UI_Window* parent_window, const UI_FocusControl* control, float x, float y, float width, float height)
{
    if (UI_focus_next_number(parent_window) == 0)
    {
        return;
    }

    controls[control_count++] = *control;

    if (focus_window->focus == 0 && control->is_default)
    {
        focus_window->focus = control_count;
    }

    if (focus_window->focus != control_count || !focus_window->focus_visible)
    {
        return;
    }

    // A window opened over this one, as an error, ended the edition
    if (control->is_text && control->enabled && UI_active_editor == NULL)
    {
        edit_text(control);
    }

    if (UI_active_editor == NULL || UI_active_editor == control->sender)
    {
        UI_rect_render(x, y, width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->FOCUS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->FOCUS_BORDER_COLOR, false);
    }
}

void UI_focus_reset(UI_Window* window)
{
    window->focus = 0;
    window->focus_visible = false;
}

// The control can be disabled while it has the focus (the button that deletes the last custom model): then the key does nothing
bool UI_focus_return(const UI_Window* window)
{
    const UI_FocusControl* control = get_control(window);
    if (control == NULL || !control->return_presses || !is_mark_visible(window))
    {
        return false;
    }

    if (control->enabled)
    {
        run(control, KEYBOARD_KEY_RETURN);
    }

    return true;
}

bool UI_focus_key(UI_Window* window, uint8_t key, bool repeat, bool shift)
{
    if (key == KEYBOARD_KEY_TAB)
    {
        if (window == focus_window)
        {
            move_focus(window, shift);
        }
        return true;
    }

    if (window == focus_window && window->flags & UI_WINDOW_ARROWS_MOVE_FOCUS && menu_key(window, key))
    {
        return true;
    }

    const UI_FocusControl* control = get_control(window);
    if (control == NULL)
    {
        return false;
    }

    if (key == KEYBOARD_KEY_SPACE)
    {
        if (control->press == NULL || !is_mark_visible(window))
        {
            return false;
        }

        // Holding the key doesn't press it again
        if (control->enabled && !repeat)
        {
            run(control, key);
        }
        return true;
    }

    if (control->enabled && control->key != NULL)
    {
        run(control, key);
    }

    return false;
}
