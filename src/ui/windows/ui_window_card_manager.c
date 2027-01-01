#include "ui_window_card_manager.h"

#include <stdio.h>
#include "settings.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_button.h"
#include "ui_check.h"
#include "ui_actions.h"
#include "ui_window_open_file.h"
#include "divmmc.h"
#include "sd_card.h"
#include "file_type.h"
#include "rzx.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define NAME_PADDING    6.0f
#define LIGHT_SIZE      8.0f
#define SECTORS_PER_MB  (1024 * 1024 / SD_CARD_SECTOR_SIZE)

static void on_select_card(const char* file_name)
{
    if (file_name != NULL && file_name[0])
    {
        snprintf(Settings_current.devices.divmmc_card_path, sizeof(Settings_current.devices.divmmc_card_path), "%s", file_name);
        UI_action_restart_divmmc();
    }
}

static void open_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, FILE_TYPE_CARD, on_select_card);
}

// The Spectrum goes on, as when the card of a real one is taken out. A new one does need a reset: the system remembers things of the last card,
// and would write them on it
static void eject_click(void)
{
    Settings_current.devices.divmmc_card_path[0] = '\0';
    SD_card_eject();
}

static void read_only_click(void)
{
    Settings_current.devices.divmmc_card_read_only = !Settings_current.devices.divmmc_card_read_only;
    SD_card_set_read_only(Settings_current.devices.divmmc_card_read_only);
    UI_action_show_card_read_only();
}

static void render_name(float x, float y, float width)
{
    const char* path = Settings_current.devices.divmmc_card_path;
    const float size = UI_theme_current->TOOL_BUTTON_SIZE;
    const bool inserted = SD_card_is_inserted();

    UI_rect_render(x, y, width, size, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    UI_text_render_trim(path[0] != '\0' ? UI_action_get_card_name(path) : "(Empty)", x + NAME_PADDING, y,
        inserted ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR, width - NAME_PADDING * 3.0f - LIGHT_SIZE);

    if (SD_card_is_active())
    {
        UI_rect_fill(x + width - NAME_PADDING - LIGHT_SIZE, y + (size - LIGHT_SIZE) / 2.0f, LIGHT_SIZE, LIGHT_SIZE, LIGHT_SIZE / 2.0f, UI_THEME_COLOR_SPECTRUM_GREEN);
    }
}

static void render_state(float x, float y)
{
    char text[96];
    const float* color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;

    if (!Settings_current.devices.divmmc)
    {
        snprintf(text, sizeof(text), "The DivMMC is turned off in the settings.");
    }
    else if (!DivMMC_connected)
    {
        snprintf(text, sizeof(text), "The DivMMC isn't connected.");
    }
    else if (!SD_card_is_inserted())
    {
        snprintf(text, sizeof(text), "%s", Settings_current.devices.divmmc_card_path[0] != '\0' ? "The image or folder can't be read." : "No card.");
    }
    else if (SD_card_is_folder())
    {
        snprintf(text, sizeof(text), "A folder of this computer, always read only.");
    }
    else
    {
        const bool refused = !SD_card_is_writable() && !Settings_current.devices.divmmc_card_read_only;
        snprintf(text, sizeof(text), refused ? "%u MB. Its file can't be written." : "%u MB", SD_card_get_sector_count() / SECTORS_PER_MB);
        color = refused ? UI_theme_current->CONTROLS_TEXT_COLOR : color;
    }

    UI_text_render(text, x, y, color);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float right_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING;
    const float row_height = UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
    const bool enabled = Settings_current.devices.divmmc && !Rzx_recording;
    const bool has_card = Settings_current.devices.divmmc_card_path[0] != '\0';
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = (uint16_t)(UI_SMALL_BUTTON | (enabled ? 0 : UI_BUTTON_DISABLED)), .click = open_click },
        "Insert the image of a card, or a folder. The Spectrum is reset", &x, &y);
    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_EJECT, .flags = (uint16_t)(UI_SMALL_BUTTON | (enabled && has_card ? 0 : UI_BUTTON_DISABLED)), .click = eject_click },
        "Eject the card", &x, &y);
    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    render_name(x, y, right_x - x);

    x = left_x;
    y += row_height;
    const bool is_folder = SD_card_is_folder();
    UI_check_render(window, &(UI_Check){ "Read only", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, is_folder ? UI_CHECK_DISABLED : 0, is_folder || Settings_current.devices.divmmc_card_read_only, read_only_click }, &x, &y);

    y += row_height;
    render_state(left_x, y);
}

static void on_close(void)
{
    UI_window_save_layout(&UI_window_card_manager, &Settings_current.windows.card_manager);
}

UI_Window UI_window_card_manager =
{
    "SD card manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    340.0f, 149.0f, 800.0f, 149.0f
};

void UI_window_card_manager_open(void)
{
    if (!UI_window_restore_layout(&UI_window_card_manager, &Settings_current.windows.card_manager))
    {
        UI_window_card_manager.x = UI_viewport_width - UI_window_card_manager.width - 10.0f;
        UI_window_card_manager.y = 10.0f;
    }

    UI_window_open(&UI_window_card_manager);
}
