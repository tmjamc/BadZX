#include "ui_window_disk_manager.h"

#include <stdio.h>
#include "settings.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_button.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "snapshot.h"
#include "resources.h"
#include "main.h"
#include "memory.h"
#include "ui_window_open_file.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_BETA_NOT_LOADED  UI_TEXT_ICON_WARNING " Disk not loaded.\n" UI_TEXT_DIM "The file is not a readable TR-DOS disk."
#define MESSAGE_P3DOS_NOT_LOADED UI_TEXT_ICON_WARNING " Disk not loaded.\n" UI_TEXT_DIM "The file is not a readable +3 disk."

static void button_beta_open_click(void);
static void button_beta_eject_click(void);
static void button_p3dos_open_click(void);
static void button_p3dos_eject_click(void);

static UI_Button buttons_beta_open[4] =
{
    { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_beta_open_click },
    { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_beta_open_click },
    { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_beta_open_click },
    { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_beta_open_click }
};

static UI_Button buttons_beta_eject[4] =
{
    { .text = UI_TEXT_ICON_EJECT, .click = button_beta_eject_click },
    { .text = UI_TEXT_ICON_EJECT, .click = button_beta_eject_click },
    { .text = UI_TEXT_ICON_EJECT, .click = button_beta_eject_click },
    { .text = UI_TEXT_ICON_EJECT, .click = button_beta_eject_click }
};

static UI_Button buttons_p3dos_open[2] =
{
    { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_p3dos_open_click },
    { .text = UI_TEXT_ICON_FOLDER_OPEN, .click = button_p3dos_open_click }
};

static UI_Button buttons_p3dos_eject[2] =
{
    { .text = UI_TEXT_ICON_EJECT, .click = button_p3dos_eject_click },
    { .text = UI_TEXT_ICON_EJECT, .click = button_p3dos_eject_click }
};

static void on_select_beta_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    UI_window_disk_manager_beta_insert(UI_window_disk_manager_drive, file_name);
}

static void on_select_p3dos_file(const char* file_name)
{
    if (file_name == NULL || !file_name[0])
    {
        return;
    }

    UI_window_disk_manager_p3dos_insert(UI_window_disk_manager_drive, file_name);
}

static void button_beta_open_click(void)
{
    UI_window_disk_manager_drive = -1;
    for (int i = 0; i < 4; i++)
    {
        if (UI_hover_sender == &buttons_beta_open[i])
        {
            UI_window_disk_manager_drive = i;
            break;
        }
    }

    if (UI_window_disk_manager_drive == -1)
    {
        return;
    }

    UI_window_open_file_open(OPEN, UI_FILE_FILTER_FLOPPY_BETA, on_select_beta_file);
}

static void button_beta_eject_click(void)
{
    for (int i = 0; i < 4; i++)
    {
        if (UI_hover_sender == &buttons_beta_eject[i])
        {
            WD_eject_disk(i);
            break;
        }
    }
}

static void button_p3dos_open_click(void)
{
    UI_window_disk_manager_drive = -1;
    for (int i = 0; i < 4; i++)
    {
        if (UI_hover_sender == &buttons_p3dos_open[i])
        {
            UI_window_disk_manager_drive = i;
            break;
        }
    }

    if (UI_window_disk_manager_drive == -1)
    {
        return;
    }

    UI_window_open_file_open(OPEN, UI_FILE_FILTER_FLOPPY_P3DOS, on_select_p3dos_file);
}

static void button_p3dos_eject_click(void)
{
    for (int i = 0; i < 4; i++)
    {
        if (UI_hover_sender == &buttons_p3dos_eject[i])
        {
            UPD_eject_disk(i);
            break;
        }
    }
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    bool beta_enabled = Model_current->beta_disk;

    UI_text_render("Beta disk interface", x, y, beta_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;

    float left_x = x;
    char buffer[MAX_PATH + 1];

    for (int i = 0; i < 4; i++)
    {
        x = left_x;
        buttons_beta_open[i].flags = UI_SMALL_BUTTON | (beta_enabled ? 0 : UI_BUTTON_DISABLED);
        buttons_beta_open[i].width = UI_theme_current->TOOL_BUTTON_SIZE;
        buttons_beta_open[i].height = UI_theme_current->TOOL_BUTTON_SIZE;
        if (UI_button_render(window, &buttons_beta_open[i], &x, &y))
        {
            UI_set_tooltip("Open disk file");
        }

        x += UI_theme_current->TOOL_BUTTON_MARGIN;
        buttons_beta_eject[i].flags = UI_SMALL_BUTTON | (beta_enabled ? 0 : UI_BUTTON_DISABLED);
        buttons_beta_eject[i].width = UI_theme_current->TOOL_BUTTON_SIZE;
        buttons_beta_eject[i].height = UI_theme_current->TOOL_BUTTON_SIZE;
        if (UI_button_render(window, &buttons_beta_eject[i], &x, &y))
        {
            UI_set_tooltip("Eject disk");
        }

        x += UI_theme_current->TOOL_BUTTON_MARGIN;
        snprintf(buffer, MAX_PATH, UI_TEXT_FONT_SMALL "Drive %c", i + 'A');
        UI_rect_render(x, y, window->width - x + window->x - UI_theme_current->WINDOW_CLIENT_PADDING, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
        UI_rect_render(x + UI_theme_current->CONTROLS_BORDER_WIDTH, y + UI_theme_current->CONTROLS_BORDER_WIDTH, 52.0f, UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 0.0f, 0.0f, 0.0f, UI_theme_current->CONTROLS_BORDER_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
        UI_text_render(buffer, x + 6.0f, y, beta_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_text_render_trim(WD_disks[i] == NULL ? "(Empty)" : WD_disks[i]->file_name, x + 60.0f, y, beta_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR, window->width - 160.0f);

        y += UI_theme_current->CONTROLS_MARGIN + UI_theme_current->TOOL_BUTTON_SIZE;
    }

    bool p3dos_enabled = Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID;

    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    UI_text_render("+3 dos interface", x, y, p3dos_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;

    for (int i = 0; i < 2; i++)
    {
        x = left_x;
        buttons_p3dos_open[i].flags = UI_SMALL_BUTTON | (p3dos_enabled ? 0 : UI_BUTTON_DISABLED);
        buttons_p3dos_open[i].width = UI_theme_current->TOOL_BUTTON_SIZE;
        buttons_p3dos_open[i].height = UI_theme_current->TOOL_BUTTON_SIZE;
        if (UI_button_render(window, &buttons_p3dos_open[i], &x, &y))
        {
            UI_set_tooltip("Open disk file");
        }

        x += UI_theme_current->TOOL_BUTTON_MARGIN;
        buttons_p3dos_eject[i].flags = UI_SMALL_BUTTON | (p3dos_enabled ? 0 : UI_BUTTON_DISABLED);
        buttons_p3dos_eject[i].width = UI_theme_current->TOOL_BUTTON_SIZE;
        buttons_p3dos_eject[i].height = UI_theme_current->TOOL_BUTTON_SIZE;
        if (UI_button_render(window, &buttons_p3dos_eject[i], &x, &y))
        {
            UI_set_tooltip("Eject disk");
        }

        x += UI_theme_current->TOOL_BUTTON_MARGIN;
        snprintf(buffer, MAX_PATH, UI_TEXT_FONT_SMALL "Drive %c", i + 'A');
        UI_rect_render(x, y, window->width - x + window->x - UI_theme_current->WINDOW_CLIENT_PADDING, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
        UI_rect_render(x + UI_theme_current->CONTROLS_BORDER_WIDTH, y + UI_theme_current->CONTROLS_BORDER_WIDTH, 52.0f, UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 0.0f, 0.0f, 0.0f, UI_theme_current->CONTROLS_BORDER_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
        UI_text_render(buffer, x + 6.0f, y, p3dos_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_text_render_trim(UPD_disks[i] == NULL ? "(Empty)" : UPD_disks[i]->file_name, x + 60.0f, y, p3dos_enabled ? UI_theme_current->CONTROLS_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR, window->width - 160.0f);

        y += UI_theme_current->CONTROLS_MARGIN + UI_theme_current->TOOL_BUTTON_SIZE;
    }
}

static void on_close(void)
{
    Settings_current.windows.disk_manager_pinned = (UI_window_disk_manager.flags & UI_WINDOW_PINNED) != 0;
    Settings_current.windows.disk_manager_left = (int)UI_window_disk_manager.x;
    Settings_current.windows.disk_manager_top = (int)UI_window_disk_manager.y;
    Settings_current.windows.disk_manager_width = (int)UI_window_disk_manager.width;
}

UI_Window UI_window_disk_manager =
{
    "Disk manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 318.0f, 0.0f, 318.0f
};

int UI_window_disk_manager_drive = -1;

void UI_window_disk_manager_open(void)
{
    UI_window_disk_manager.flags |= (Settings_current.windows.disk_manager_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_disk_manager.x = (float)Settings_current.windows.disk_manager_left;
    UI_window_disk_manager.y = (float)Settings_current.windows.disk_manager_top;
    UI_window_disk_manager.width = max(UI_window_disk_manager.min_width, (float)Settings_current.windows.disk_manager_width);
    UI_window_disk_manager.height = UI_window_disk_manager.min_height;

    if (UI_window_disk_manager.x == 0.0f && UI_window_disk_manager.y == 0.0f)
    {
        UI_window_disk_manager.x = UI_viewport_width - UI_window_disk_manager.width - 10.0f;
        UI_window_disk_manager.y = 10.0f;
    }

    if (UI_window_disk_manager.width == 0.0f)
    {
        UI_window_disk_manager.width = 400.0f;
    }

    UI_window_open(&UI_window_disk_manager);
}

void UI_window_disk_manager_beta_insert(int drive, const char* file_name)
{
    if (!WD_insert_disk(drive, file_name))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_BETA_NOT_LOADED);
        return;
    }

    if (drive == 0 && Settings_current.devices.auto_load_media)
    {
        Snapshot_Z80Result result;
        Snapshot_Z80* snapshot = Snapshot_z80_read_from_resource(IDR_SNAPSHOT_128K_PENTAGON_TRD_RUN, &result);
        if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
        {
            return;
        }

        Snapshot_z80_apply(snapshot);
        Snapshot_z80_free(snapshot);

        int entries = 128;
        int entry_start = 0;
        int entry_length = 16;

        if (WD_disks[0]->scl)
        {
            if (WD_disks[0]->data[8] < 128)
            {
                entries = WD_disks[0]->data[8];
            }
            entry_start = 9;
            entry_length = 14;
        }

        for (int i = 0; i < entries; i++)
        {
            uint8_t* ptr = WD_disks[0]->data + entry_start + i * entry_length;
            if (ptr[0] == 0x00)
            {
                break;
            }
            if (ptr[0] == 0x01 || ptr[8] != 'B')
            {
                continue;
            }
            for (int j = 0; j < 8; j++)
            {
                Memory_write((uint16_t)(0x5d3e + j), *(ptr + j));
            }
            if (strncmp("boot    ", (const char*)ptr, 8) == 0)
            {
                break;
            }
        }

        Main_set_paused(false);
    }
}

void UI_window_disk_manager_p3dos_insert(int drive, const char *file_name)
{
    if (!UPD_insert_disk(drive, file_name))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_P3DOS_NOT_LOADED);
        return;
    }

    if (drive == 0 && Settings_current.devices.auto_load_media)
    {
        Snapshot_Z80Result result;
        Snapshot_Z80* snapshot = Snapshot_z80_read_from_resource(IDR_SNAPSHOT_128K_P3_LOAD_DSK, &result);
        if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
        {
            return;
        }

        Snapshot_z80_apply(snapshot);
        Snapshot_z80_free(snapshot);
    }
}
