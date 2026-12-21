#include "ui_window_sound_manager.h"

#include <stdlib.h>
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_list.h"
#include "audio.h"
#include "str.h"
#include "jobs.h"
#include "main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void on_close(void)
{
    Settings_current.windows.sound_manager_pinned = (UI_window_sound_manager.flags & UI_WINDOW_PINNED) != 0;
    Settings_current.windows.sound_manager_left = (int)UI_window_sound_manager.x;
    Settings_current.windows.sound_manager_top = (int)UI_window_sound_manager.y;
    Settings_current.windows.sound_manager_width = (int)UI_window_sound_manager.width;
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    #pragma region volumes
    #pragma endregion

    #pragma region ay stereo mode
    #pragma endregion

    #pragma region waves
    #pragma endregion
}

UI_Window UI_window_sound_manager =
{
    "Sound manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 600.0f, 0.0f, 600.0f
};

void UI_window_sound_manager_open(void)
{
    UI_window_sound_manager.flags |= (Settings_current.windows.sound_manager_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_sound_manager.x = (float)Settings_current.windows.sound_manager_left;
    UI_window_sound_manager.y = (float)Settings_current.windows.sound_manager_top;
    UI_window_sound_manager.width = max(UI_window_sound_manager.min_width, (float)Settings_current.windows.sound_manager_width);
    UI_window_sound_manager.height = UI_window_sound_manager.min_height;

    if (UI_window_sound_manager.x == 0.0f && UI_window_sound_manager.y == 0.0f)
    {
        UI_window_sound_manager.x = UI_viewport_width - UI_window_sound_manager.width - 10.0f;
        UI_window_sound_manager.y = 10.0f;
    }

    if (UI_window_sound_manager.width == 0.0f)
    {
        UI_window_sound_manager.width = 400.0f;
    }

    UI_window_open(&UI_window_sound_manager);
}