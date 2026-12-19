#include "ui_window_notification.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <windows.h>
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "ui_rect.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_line.h"
#include "ui_theme.h"
#include "tape_player.h"
#include "ui_window_tape_manager.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define HIDE_DELAY_TICKS    (5 * UI_ticks_per_second.QuadPart)
#define FADE_TICKS          2500000.0f

static LARGE_INTEGER last_tick;
static LONGLONG hide_delay_ticks = 0;
static float visibility_factor = 0.0f;
static float visibility_factor_delta = 0.0f;
static UI_NotificationType notification_type;
static const char* notification_message;

static void update_visibility(UI_Window* window)
{
    LARGE_INTEGER current_tick;
    QueryPerformanceCounter(&current_tick);
    const LONGLONG delta_ticks = current_tick.QuadPart - last_tick.QuadPart;
    last_tick = current_tick;

    if (hide_delay_ticks > 0)
    {
        if (visibility_factor < 1.0f)
        {
            visibility_factor_delta = 1.0f;
        }
        if (UI_mouse_x < window->x || UI_mouse_x > window->x + window->width || UI_mouse_y < window->y || UI_mouse_y > window->y + window->height)
        {
            hide_delay_ticks -= delta_ticks;
        }
    }
    else if (visibility_factor > 0.0f)
    {
        visibility_factor_delta = -1.0f;
    }

    if (visibility_factor_delta != 0.0f)
    {
        visibility_factor += visibility_factor_delta * ((float)delta_ticks) / FADE_TICKS;
        if (visibility_factor > 1.0f)
        {
            visibility_factor = 1.0f;
            visibility_factor_delta = 0.0f;
        }
        if (visibility_factor < 0.0f)
        {
            visibility_factor = 0.0f;
            visibility_factor_delta = 0.0f;
        }
    }
}

static void render_tape(const UI_Window* window)
{
    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_CLIENT_PADDING;

    char buffer[100];

    int block_index;
    int block_count;
    const char* block_description;
    UI_window_tape_manager_get_block_status(&block_index, &block_count, &block_description);

    const char* status = Tape_player_get_status();
    if (status[1] == UI_TEXT_ICON_STOP[1])
    {
        UI_text_render(status, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    }
    else if (status[1] == UI_TEXT_ICON_PLAY[1])
    {
        snprintf(buffer, 100, status, block_index, block_count);
        UI_text_render(buffer, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
        
        // const float left_x = x;

        // x += UI_text_length(buffer) + 10.0f;
        // if (Tape_edge_detected)
        // {
        //     UI_text_render("EDGE", x, y, UI_THEME_COLOR_ORANGE);
        // }
        
        // x += 46.0f;
        // if (Tape_delay_detected)
        // {
        //     UI_text_render("DELAY", x, y, UI_THEME_COLOR_ORANGE);
        // }

        // x = left_x;
    }
    // else if (status[1] == UI_TEXT_ICON_PAUSE[1])
    // {
    //     snprintf(buffer, 100, status, Tape_player_get_seconds_to_next_edge());
    //     UI_text_render(buffer, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    // }

    y += UI_text_line_height();
    UI_text_render(block_description, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;
    UI_rect_render(x, y, window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f, 6.0f, 3.0f, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);

    const float progress = Tape_player_get_progress();
    if (progress > 0.0f)
    {
        UI_rect_render(x + UI_theme_current->CONTROLS_BORDER_WIDTH, y + UI_theme_current->CONTROLS_BORDER_WIDTH, (window->width - (UI_theme_current->WINDOW_CLIENT_PADDING + UI_theme_current->CONTROLS_BORDER_WIDTH) * 2.0f) * progress, 6.0f - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 0.0f, 0.0f, 0.0f, UI_theme_current->PROGRESS_BAR_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, 0);
    }

    for (int i = 0 ; i < Tape_player_progress_stop_points_count; i++)
    {
        if (Tape_player_progress_stop_points[i] == 1.0f)
        {
            break;
        }
        const float stop_point_x = x + UI_theme_current->CONTROLS_BORDER_WIDTH + (window->width - (UI_theme_current->WINDOW_CLIENT_PADDING + UI_theme_current->CONTROLS_BORDER_WIDTH) * 2.0f) * Tape_player_progress_stop_points[i];
        UI_line_render(stop_point_x, y + UI_theme_current->CONTROLS_BORDER_WIDTH, stop_point_x, y + 6.0f - UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->PROGRESS_BAR_COLOR);
    }
}

static void render_floppy(const UI_Window* window)
{
    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_CLIENT_PADDING;

    char buffer[100];

    int* led = notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA ? &WD_led : &UPD_led;
    int* drive = notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA ? &WD_drive : &UPD_drive;
    uint8_t* side = notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA ? &WD_side : &UPD_side;
    uint8_t* track = notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA ? &WD_track : &UPD_track;
    uint8_t* sector = notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA ? &WD_sector : &UPD_sector;
    int track_count = notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA ? (WD_disks[WD_drive] == NULL ? 0 : WD_disks[WD_drive]->track_count) : (UPD_disks[UPD_drive] == NULL ? 0 : UPD_disks[UPD_drive]->track_count - 1);

    snprintf(buffer, sizeof(buffer), UI_TEXT_ICON_FLOPPY " Drive %c", *drive + 'A');
    UI_text_render(buffer, x, y, UI_theme_current->WINDOW_TITLE_BAR_TEXT_COLOR);

    y += UI_text_line_height();

    if (track_count == 0)
    {
        UI_text_render("(No disk)", x, y - 1.0f, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        return;
    }

    snprintf(buffer, sizeof(buffer), UI_TEXT_FONT_SMALL "Side: %c - Track: %02d - Sector: %02d", *side + 'A', *track, *sector);
    UI_text_render(buffer, x, y - 1.0f, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    y += UI_text_line_height();

    const float width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    const int horizontal_cells = (track_count + 1) >> 1;
    UI_rect_render(x, y, width, 20.0f, 3.0f, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    const float cell_width = width / (float)horizontal_cells;

    UI_line_render(x, y + 10.0f, x + width, y + 10.0f, UI_theme_current->CONTROLS_BORDER_COLOR);

    for (int i = 1; i < horizontal_cells; i++)
    {
        const float cell_x = roundf(x + (float)i * cell_width + 1.0f);
        UI_line_render(cell_x, y, cell_x, y + 20.0f, UI_theme_current->CONTROLS_BORDER_COLOR);
    }

    if (*led)
    {
        UI_rect_render(x + UI_theme_current->CONTROLS_BORDER_WIDTH + cell_width * (float)(*track % horizontal_cells), y + UI_theme_current->CONTROLS_BORDER_WIDTH + 10.0f * (float)(*track / horizontal_cells), cell_width - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 10.0f - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 0.0f, 0.0f, 0.0f, *led == 1 ? UI_THEME_COLOR_SPECTRUM_GREEN : UI_THEME_COLOR_SPECTRUM_RED, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
    }
}

static void render_message(const UI_Window* window)
{
    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render(notification_message, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
}

static void render(UI_Window* window)
{
    window->x = UI_viewport_width - window->width - 16.0f;
    window->y = UI_viewport_height - window->height - 16.0f + 80.0f * (1.0f - visibility_factor);
    
    update_visibility(window);

    const float ui_visibility_factor = UI_visibility_factor;
    UI_set_visibility_factor(visibility_factor);

    if (UI_window_render(window))
    {
        switch (notification_type)
        {
            case UI_NOTIFICATION_TYPE_FLOPPY_BETA:
            case UI_NOTIFICATION_TYPE_FLOPPY_PLUS3:
                render_floppy(window);
                break;

            case UI_NOTIFICATION_TYPE_TAPE:
                render_tape(window);
                break;

            case UI_NOTIFICATION_TYPE_MESSAGE:
                render_message(window);
                break;
        }
    }

    UI_set_visibility_factor(ui_visibility_factor);
}

UI_Window UI_window_notification =
{
    "", 0.0f, 0.0f, 352.0f, 96.0f,
    UI_WINDOW_STAY_ON_TOP | UI_WINDOW_FIXED_SIZE | UI_WINDOW_FIXED_POSITION | UI_WINDOW_NO_TITLE_BAR,
    render
};

void UI_window_notification_open(void)
{
    UI_window_open(&UI_window_notification);
    QueryPerformanceCounter(&last_tick);
}

void UI_window_notification_notify(UI_NotificationType type, const char* message)
{
    notification_type = type;
    notification_message = message;
    hide_delay_ticks = HIDE_DELAY_TICKS;
}
