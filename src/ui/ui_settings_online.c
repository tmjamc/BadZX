#include "ui_settings_online.h"

#include <stdbool.h>
#include <stddef.h>
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_check.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static bool game_lookup;

static void load(void)
{
    game_lookup = Settings_current.game_lookup == SETTINGS_GAME_LOOKUP_ON;
}

static void apply(void)
{
    // If it wasn't changed, the open dialog still has to ask
    if (game_lookup != (Settings_current.game_lookup == SETTINGS_GAME_LOOKUP_ON))
    {
        Settings_current.game_lookup = game_lookup ? SETTINGS_GAME_LOOKUP_ON : SETTINGS_GAME_LOOKUP_OFF;
    }
}

static void game_lookup_click(void)
{
    game_lookup = !game_lookup;
}

static void render(const UI_Window* window, float x, float y)
{
    const float left_x = x;
    UI_check_render(window, &(UI_Check){ "Look for information about the games online", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, game_lookup, game_lookup_click }, &x, &y);

    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    UI_text_render(
        "The open window shows the title, the authors, the machine and the\n"
        "screens of the selected game. They come from ZXInfo (zxinfo.dk),\n"
        "with the data of ZXDB, and are kept on this computer.\n"
        "\n"
        "ZXInfo receives a code calculated from the contents of the file and,\n"
        "if it doesn't know it, the name of the file. As any website, it also\n"
        "sees your IP address. Your files are never sent.", left_x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

UI_SettingsPage UI_settings_online =
{
    UI_TEXT_ICON_SEARCH " Online", 488.0f, 216.0f, load, NULL, render, NULL, NULL, apply
};
