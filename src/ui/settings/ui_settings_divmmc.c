#include "ui_settings_divmmc.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_check.h"
#include "ui_button.h"
#include "ui_actions.h"
#include "ui_window_open_file.h"
#include "file_type.h"
#include "divmmc.h"
#include "main.h"
#include "paths.h"
#include "rzx.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAGE_WIDTH  488.0f
#define LABEL_WIDTH 90.0f

static bool is_connected;
static char rom_path[PATHS_SIZE];
static char card_path[PATHS_SIZE];

static void load(void)
{
    is_connected = Settings_current.devices.divmmc;
    snprintf(rom_path, sizeof(rom_path), "%s", Settings_current.devices.divmmc_rom_path);
    snprintf(card_path, sizeof(card_path), "%s", Settings_current.devices.divmmc_card_path);
}

static void apply(void)
{
    Settings_Devices* devices = &Settings_current.devices;
    const bool are_files_changed = strcmp(rom_path, devices->divmmc_rom_path) != 0 || strcmp(card_path, devices->divmmc_card_path) != 0;
    const bool needs_reset = is_connected != devices->divmmc || (is_connected && are_files_changed);

    devices->divmmc = is_connected;
    snprintf(devices->divmmc_rom_path, sizeof(devices->divmmc_rom_path), "%s", rom_path);
    snprintf(devices->divmmc_card_path, sizeof(devices->divmmc_card_path), "%s", card_path);

    if (needs_reset)
    {
        DivMMC_load();
        UI_action_show_divmmc_error();
        Main_reset();
    }
}

static void connected_click(void)
{
    is_connected = !is_connected;
}

static void on_select_rom(const char* file_name)
{
    snprintf(rom_path, sizeof(rom_path), "%s", file_name);
}

static void on_select_card(const char* file_name)
{
    snprintf(card_path, sizeof(card_path), "%s", file_name);
}

static void open_rom_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, FILE_TYPE_ROM, on_select_rom);
}

static void open_card_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, FILE_TYPE_CARD, on_select_card);
}

static void remove_rom_click(void)
{
    rom_path[0] = '\0';
}

static void remove_card_click(void)
{
    card_path[0] = '\0';
}

static void render_file(const UI_Window* window, const char* label, const char* path, UI_Button* open, const char* open_tooltip, UI_Button* remove, const char* remove_tooltip, float left_x, float y)
{
    const bool empty = path[0] == '\0';
    const float buttons_x = left_x + PAGE_WIDTH - UI_theme_current->TOOL_BUTTON_SIZE * 2.0f - UI_theme_current->TOOL_BUTTON_MARGIN;

    UI_text_render(label, left_x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    float x = left_x + LABEL_WIDTH;
    UI_text_render_trim(empty ? "(None)" : Paths_get_file_name(path), x, y,
        empty ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR, buttons_x - UI_theme_current->CONTROLS_MARGIN - x);

    x = buttons_x;
    UI_tool_button_render(window, open, open_tooltip, &x, &y);
    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, remove, remove_tooltip, &x, &y);
}

static uint16_t get_button_flags(bool enabled)
{
    return (uint16_t)(UI_SMALL_BUTTON | (enabled ? 0 : UI_BUTTON_DISABLED));
}

static void render(const UI_Window* window, float x, float y)
{
    // A change starts the Spectrum again, and it can't be recorded with the DivMMC
    const bool enabled = !Rzx_recording;
    const float left_x = x;
    const float row_height = UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;

    UI_check_render(window, &(UI_Check){ "DivMMC interface", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, enabled ? 0 : UI_CHECK_DISABLED, is_connected, connected_click }, &x, &y);

    y += row_height;
    render_file(window, "ROM", rom_path,
        &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = get_button_flags(enabled), .click = open_rom_click }, "Open a ROM file, also inside the zip of esxDOS",
        &(UI_Button){ .text = UI_TEXT_ICON_CROSS, .flags = get_button_flags(enabled && rom_path[0] != '\0'), .click = remove_rom_click }, "Remove the ROM", left_x, y);

    y += row_height;
    render_file(window, "SD card", card_path,
        &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = get_button_flags(enabled), .click = open_card_click }, "Open the image of a card (.img or .mmc)",
        &(UI_Button){ .text = UI_TEXT_ICON_CROSS, .flags = get_button_flags(enabled && card_path[0] != '\0'), .click = remove_card_click }, "Remove the card", left_x, y);

    y += row_height;
    UI_text_render(
        "It loads programs from an SD card, with a system as esxDOS, whose\n"
        "ROM isn't included. The card needs the files of the same version.\n"
        "For now the card can't be written.\n"
        "\n"
        "Its NMI button opens the menu of esxDOS. The Spectrum is reset when\n"
        "these options change. It isn't connected in the models with a Beta\n"
        "Disk, as the Pentagon, and it can't be used in RZX recordings.", left_x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    if (!enabled)
    {
        UI_text_render(UI_TEXT_ICON_WARNING " It can't be changed while recording.", left_x, y + UI_theme_current->TOOL_BUTTON_SIZE * 7.0f, UI_theme_current->CONTROLS_TEXT_COLOR);
    }
}

UI_SettingsPage UI_settings_divmmc =
{
    UI_TEXT_ICON_HARD_DISK " DivMMC", PAGE_WIDTH, 316.0f, load, NULL, render, NULL, NULL, apply
};
