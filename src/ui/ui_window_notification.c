#include "ui_window_notification.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include "platform.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"
#include "rzx.h"
#include "ui_rect.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_line.h"
#include "ui_theme.h"
#include "tape_player.h"
#include "ui_window_tape_manager.h"
#include "ui_window_rewind.h"
#include "main.h"
#include "settings.h"
#include "shortcuts.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define HIDE_DELAY_TICKS    (5 * PLATFORM_TICKS_PER_SECOND)
#define FADE_TICKS          2500000.0f
#define FRAMES_PER_SECOND   50

static int64_t last_tick;
static int64_t hide_delay_ticks = 0;
static float visibility_factor = 0.0f;
static float visibility_factor_delta = 0.0f;
static UI_NotificationType notification_type;
static const char* notification_message;

static void update_visibility(UI_Window* window)
{
    const int64_t current_tick = Platform_get_ticks();
    const int64_t delta_ticks = current_tick - last_tick;
    last_tick = current_tick;

    if (hide_delay_ticks <= 0 && Rzx_recording)
    {
        notification_type = UI_NOTIFICATION_TYPE_RECORDING;
    }
    else if (notification_type == UI_NOTIFICATION_TYPE_RECORDING && !Rzx_recording)
    {
        hide_delay_ticks = 0;
    }

    // The rewind uses Esc
    if (notification_type == UI_NOTIFICATION_TYPE_PAUSED && (!Main_paused || Main_rewinding))
    {
        hide_delay_ticks = 0;
    }

    if (hide_delay_ticks > 0 || Rzx_recording)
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

    if (Tape_player_is_playing)
    {
        snprintf(buffer, sizeof(buffer), UI_TEXT_ICON_PLAY " Tape playing block (%d/%d)", block_index, block_count);
        UI_text_render(buffer, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    }
    else
    {
        UI_text_render(UI_TEXT_ICON_STOP " Tape stopped", x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    }

    y += UI_text_line_height();
    UI_text_render(block_description, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;
    UI_rect_render_progress(x, y, window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f, Tape_player_get_progress());

    for (int i = 0 ; i < Tape_player_progress_stop_points_count; i++)
    {
        if (Tape_player_progress_stop_points[i] == 1.0f)
        {
            break;
        }
        const float stop_point_x = x + UI_theme_current->CONTROLS_BORDER_WIDTH + (window->width - (UI_theme_current->WINDOW_CLIENT_PADDING + UI_theme_current->CONTROLS_BORDER_WIDTH) * 2.0f) * Tape_player_progress_stop_points[i];
        UI_line_render(stop_point_x, y + UI_theme_current->CONTROLS_BORDER_WIDTH, stop_point_x, y + UI_PROGRESS_BAR_HEIGHT - UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->PROGRESS_BAR_COLOR);
    }
}

static void render_floppy(const UI_Window* window)
{
    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_CLIENT_PADDING;

    char buffer[100];

    int led;
    int drive;
    uint8_t side;
    uint8_t track;
    uint8_t sector;
    int track_count; // 0 without a disk

    if (notification_type == UI_NOTIFICATION_TYPE_FLOPPY_BETA)
    {
        led = WD_led;
        drive = WD_drive;
        side = WD_side;
        track = WD_track;
        sector = WD_sector;
        track_count = WD_disks[drive] != NULL ? WD_disks[drive]->track_count : 0;
    }
    else
    {
        led = UPD_led;
        drive = UPD_drive;
        side = UPD_side;
        track = UPD_track;
        sector = UPD_sector;
        track_count = UPD_disks[drive] != NULL ? UPD_disks[drive]->track_count - 1 : 0;
    }

    snprintf(buffer, sizeof(buffer), UI_TEXT_ICON_FLOPPY " Drive %c", drive + 'A');
    UI_text_render(buffer, x, y, UI_theme_current->WINDOW_TITLE_BAR_TEXT_COLOR);

    y += UI_text_line_height();

    if (track_count == 0)
    {
        UI_text_render("(No disk)", x, y - 1.0f, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        return;
    }

    snprintf(buffer, sizeof(buffer), UI_TEXT_FONT_SMALL "Side: %c - Track: %02d - Sector: %02d", side + 'A', track, sector);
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

    if (led)
    {
        const float* led_color = led == 1 ? UI_THEME_COLOR_SPECTRUM_GREEN : UI_THEME_COLOR_SPECTRUM_RED;
        UI_rect_fill(x + UI_theme_current->CONTROLS_BORDER_WIDTH + cell_width * (float)(track % horizontal_cells), y + UI_theme_current->CONTROLS_BORDER_WIDTH + 10.0f * (float)(track / horizontal_cells), cell_width - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 10.0f - UI_theme_current->CONTROLS_BORDER_WIDTH * 2.0f, 0.0f, led_color);
    }
}

static void render_recording(const UI_Window* window)
{
    const float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float y = window->y + UI_theme_current->WINDOW_CLIENT_PADDING;

    char buffer[100];
    const uint32_t seconds = Rzx_frames_recorded / FRAMES_PER_SECOND;
    snprintf(buffer, sizeof(buffer), UI_TEXT_ICON_RECORD " Recording." UI_TEXT_DETAIL "Length %u:%02u.", seconds / 60, seconds % 60);
    UI_text_render(buffer, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
}

static void render_paused(const UI_Window* window)
{
    const float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float y = window->y + UI_theme_current->WINDOW_CLIENT_PADDING;

    char shortcut[SHORTCUTS_TEXT_SIZE];
    Shortcuts_get_text(Shortcuts_get_effective(SHORTCUTS_ACTION_PAUSE, Settings_current.shortcuts[SHORTCUTS_ACTION_PAUSE]), shortcut, sizeof(shortcut));

    char buffer[100];
    snprintf(buffer, sizeof(buffer), UI_TEXT_ICON_PAUSE " Emulation paused." UI_TEXT_DETAIL "Press %s to resume.", shortcut);
    UI_text_render(buffer, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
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
    window->y = UI_viewport_height - window->height - 16.0f + 80.0f * (1.0f - visibility_factor) - UI_window_rewind_height();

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

            case UI_NOTIFICATION_TYPE_RECORDING:
                render_recording(window);
                break;

            case UI_NOTIFICATION_TYPE_PAUSED:
                render_paused(window);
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
    last_tick = Platform_get_ticks();
}

void UI_window_notification_notify(UI_NotificationType type, const char* message)
{
    notification_type = type;
    notification_message = message;
    hide_delay_ticks = HIDE_DELAY_TICKS;
}
