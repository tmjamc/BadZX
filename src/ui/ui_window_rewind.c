#include "ui_window_rewind.h"

#include <stdio.h>
#include <math.h>
#include "glad/gl.h"
#include "compiler.h"
#include "main.h"
#include "rewind.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_pictures.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WINDOW_MARGIN     16.0f
#define WINDOW_MAX_WIDTH  1032.0f // Ten pictures
#define TIME_SIZE         16

static UI_Pictures pictures;
static int pictures_version = 0; // The numbers are used again each time
static bool was_rewinding = false;

static void format_time(char text[TIME_SIZE], int index)
{
    snprintf(text, TIME_SIZE, index == Main_rewind_count() ? "Now" : "-%.1f s", fmaxf(Main_rewind_seconds(index), 0.1f));
}

static void picture_click(void)
{
    Main_rewind_to(*(const int*)UI_hover_sender);
}

static void pictures_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    if (delta_y != 0)
    {
        Main_rewind_to(Main_rewind_index + (delta_y > 0 ? -1 : 1));
    }
}

// One picture per state, with the current one in the center
static void render_pictures(const UI_Window* window, float x, float y, float width)
{
    static int indexes[UI_PICTURES_COUNT]; // What the click receives

    const float step = UI_PICTURE_WIDTH + UI_PICTURE_GAP;
    const float cursor_x = x + roundf((width - UI_PICTURE_WIDTH) / 2.0f);
    const int side = (int)ceilf((cursor_x - x) / step);

    UI_set_scissor(x, y - UI_PICTURE_BORDER, width, UI_PICTURE_HEIGHT + UI_PICTURE_BORDER * 2.0f + UI_PICTURE_TIME_HEIGHT);

    for (int i = -side; i <= side && i + side < UI_PICTURES_COUNT; i++)
    {
        const int index = Main_rewind_index + i;
        if (index < 0 || index > Main_rewind_count())
        {
            continue;
        }

        const float picture_x = cursor_x + (float)i * step;
        char time[TIME_SIZE];
        format_time(time, index);
        UI_picture_render(&pictures, (uint32_t)index, pictures_version, Main_get_rewind_screen(index), i, time, picture_x, y);

        indexes[i + side] = index;
        const float left = fmaxf(picture_x, x);
        if (UI_is_mouse_over(window, left, y, fminf(picture_x + UI_PICTURE_WIDTH, x + width) - left, UI_PICTURE_HEIGHT))
        {
            UI_set_hover(&indexes[i + side], picture_click);
        }
    }

    glDisable(GL_SCISSOR_TEST);

    if (UI_is_mouse_over(window, x, y, width, UI_PICTURE_HEIGHT))
    {
        void* sender = UI_hover_sender;
        UI_set_hover_wheel(sender, pictures_wheel);
    }
}

static void render(UI_Window* window)
{
    // Rewind_clear can come from something that was done in another window
    const bool visible = Main_rewinding && (Rewind_has_present() || Main_rewind_records() || Main_rewind_plays());
    if (!visible)
    {
        window->height = 0.0f; // It isn't under the mouse either
        was_rewinding = false;
        return;
    }

    if (!was_rewinding)
    {
        was_rewinding = true;
        pictures_version++;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float strip_height = Main_rewind_held ? 0.0f : UI_theme_current->CONTROLS_MARGIN + UI_PICTURE_HEIGHT + UI_PICTURE_TIME_HEIGHT;
    window->width = fminf(UI_viewport_width - WINDOW_MARGIN * 2.0f, WINDOW_MAX_WIDTH);
    window->height = padding * 2.0f + UI_text_line_height() + strip_height;
    window->x = roundf((UI_viewport_width - window->width) / 2.0f);
    window->y = UI_viewport_height - window->height - WINDOW_MARGIN;

    // Whether or not the mouse has moved
    const float ui_visibility_factor = UI_visibility_factor;
    UI_set_visibility_factor(1.0f);

    if (UI_window_render(window))
    {
        const float x = window->x + padding;
        const float width = window->width - padding * 2.0f;
        float y = window->y + padding;

        char time[TIME_SIZE];
        char text[64];
        format_time(time, Main_rewind_index);
        snprintf(text, sizeof(text), UI_TEXT_ICON_REWIND " %s", time);
        UI_text_render(text, x, y, UI_theme_current->CONTROLS_HOVER_TEXT_COLOR);

        const char* help = Main_rewind_held ? "Release the key to choose the moment" :
            Main_rewind_records() ? "Left, Right: choose the moment    A key of the game: record from here    Esc: return" :
            Main_rewind_plays() ? "Left, Right: choose the moment    A key of the game: play    Esc: return" :
            "Left, Right: choose the moment    A key of the game: go on    Esc: return";
        UI_text_render(help, x + width - UI_text_width(help), y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

        if (!Main_rewind_held)
        {
            y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;
            render_pictures(window, x, y, width);
        }
    }

    UI_set_visibility_factor(ui_visibility_factor);
}

UI_Window UI_window_rewind =
{
    NULL, 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_STAY_ON_TOP | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_POSITION | UI_WINDOW_NO_TITLE_BAR,
    render
};

void UI_window_rewind_open(void)
{
    UI_window_open(&UI_window_rewind);
}

float UI_window_rewind_height(void)
{
    return UI_window_rewind.height > 0.0f ? UI_window_rewind.height + WINDOW_MARGIN : 0.0f;
}

void UI_window_rewind_clean_up(void)
{
    UI_pictures_clean_up(&pictures);
}
