#include "ui_window_rzx_manager.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "glad/gl.h"
#include "compiler.h"
#include "settings.h"
#include "main.h"
#include "models.h"
#include "rzx.h"
#include "ui_actions.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_check.h"
#include "ui_rect.h"
#include "ui_pictures.h"
#include "ui_collapsible.h"
#include "ui_window_open_file.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define INFO_LINE_COUNT      4
#define INFO_LABEL_WIDTH     80.0f
#define FRAMES_PER_SECOND    50
#define TIME_SIZE            16

#define BOOKMARK_MARGIN_FRAMES 5     // A bookmark so close to the cursor is the one where it is

#define BAR_HEIGHT           14.0f
#define BAR_CORNER_SIZE      3.0f
#define BAR_MARGIN           6.0f   // Above it, for the head of the cursor
#define MARK_WIDTH           2.0f
#define MARK_HOVER_DISTANCE  4.0f
#define CURSOR_HEAD_HEIGHT   5

#define BUTTON_GROUP_MARGIN  12.0f
#define MESSAGE_BOOKMARK     UI_TEXT_ICON_BOOKMARK " Bookmark added."
#define RECORD_COLOR         (float[]){ 0.88f, 0.28f, 0.28f, 1.0f }

static void render_info(const UI_Window* parent_window, float x, float y, float width);
static void info_expanded_changed(void);

static UI_Collapsible info =
{
    "Recording info", 0.0f, 0.0f, false, render_info, info_expanded_changed
};

static void info_expanded_changed(void)
{
    Settings_current.windows.rzx_info_expanded = info.expanded;
}

static void render_info_line(const char* label, const char* text, float x, float* y, float width)
{
    UI_text_render(label, x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    UI_text_render_trim(text[0] ? text : "-", x + INFO_LABEL_WIDTH, *y, UI_theme_current->CONTROLS_TEXT_COLOR, width - INFO_LABEL_WIDTH);
    *y += UI_text_line_height();
}

static void render_info(const UI_Window* parent_window, float x, float y, float width)
{
    (void)parent_window;

    const bool empty = !Rzx_info.creator[0] && Rzx_info.block_count == 0;
    char text[256] = "";

    if (Rzx_info.creator[0])
    {
        // The name of some programs already has the version ("SPIN 0.5")
        char version[16];
        snprintf(version, sizeof(version), " %u.%u", Rzx_info.creator_major, Rzx_info.creator_minor);
        snprintf(text, sizeof(text), "%s%s", Rzx_info.creator, strstr(Rzx_info.creator, version) == NULL ? version : "");
    }
    render_info_line("Creator:", text, x, &y, width);

    text[0] = '\0';
    for (int i = 0; i < Rzx_info.model_count; i++)
    {
        const size_t length = strlen(text);
        snprintf(text + length, sizeof(text) - length, "%s%s", i > 0 ? ", " : "", Rzx_info.models[i]->name);
    }
    render_info_line("Machine:", text, x, &y, width);

    text[0] = '\0';
    if (!empty)
    {
        const uint32_t seconds = Rzx_info.frame_count / FRAMES_PER_SECOND;
        snprintf(text, sizeof(text), "%u:%02u (%u frames)", seconds / 60, seconds % 60, Rzx_info.frame_count);
    }
    render_info_line("Length:", text, x, &y, width);

    text[0] = '\0';
    if (!empty)
    {
        snprintf(text, sizeof(text), "%d", Rzx_info.block_count);
    }
    render_info_line("Parts:", text, x, &y, width);
}

static const char* bookmark_name(Rzx_BookmarkType type)
{
    switch (type)
    {
        case RZX_BOOKMARK_START:     return "Start of the recording";
        case RZX_BOOKMARK_BREAK:     return "Reset or load";
        case RZX_BOOKMARK_TAKE_OVER: return "Recorded from here";
        default:                     return "Bookmark";
    }
}

static void format_time(char text[TIME_SIZE], uint32_t frame, bool hundredths)
{
    const uint32_t seconds = frame / FRAMES_PER_SECOND;
    const int length = snprintf(text, TIME_SIZE, "%u:%02u", seconds / 60, seconds % 60);
    if (hundredths)
    {
        snprintf(text + length, TIME_SIZE - length, ".%02u", frame % FRAMES_PER_SECOND * 100 / FRAMES_PER_SECOND);
    }
}

static uint32_t total_frames(void)
{
    return Rzx_playing ? Rzx_frames_total : Rzx_recording ? Rzx_frames_recorded : 0;
}

// Where the cursor is: while it goes to a frame, already there
static uint32_t cursor_frame(void)
{
    return Main_rzx_seeking ? Main_rzx_seek_target : Rzx_playing ? Rzx_frames_played : total_frames();
}

// Going to another point of a recording in progress stops it, to review it
static bool can_move(void)
{
    return (Rzx_playing && !Rzx_take_over_pending) || (Rzx_recording && Rzx_bookmark_count() > 0);
}

#pragma region Pictures
static UI_Pictures pictures;

static void picture_click(void)
{
    Main_seek_rzx(*(const uint32_t*)UI_hover_sender * FRAMES_PER_SECOND);
}

static void move_one_picture(bool forward)
{
    const uint32_t frame = cursor_frame();
    if (forward)
    {
        Main_seek_rzx(frame + FRAMES_PER_SECOND);
    }
    else
    {
        Main_seek_rzx(frame > FRAMES_PER_SECOND ? frame - FRAMES_PER_SECOND : 0);
    }
}

static void pictures_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    if (delta_y != 0)
    {
        move_one_picture(delta_y < 0);
    }
}

// One picture per second, with the one of the cursor in the center, or at the right while recording
static void render_pictures(const UI_Window* window, float x, float y, float width)
{
    static uint32_t seconds[UI_PICTURES_COUNT]; // What the click receives

    const float step = UI_PICTURE_WIDTH + UI_PICTURE_GAP;
    const float cursor_x = Rzx_recording ? x + width - UI_PICTURE_WIDTH - UI_PICTURE_BORDER : x + roundf((width - UI_PICTURE_WIDTH) / 2.0f);
    const bool active = total_frames() > 0;
    const int cursor_second = (int)(cursor_frame() / FRAMES_PER_SECOND);
    const int last_second = active ? (int)((total_frames() - 1) / FRAMES_PER_SECOND) : 0;
    const int before = (int)ceilf((cursor_x - x) / step);
    const int after = (int)ceilf((x + width - cursor_x - UI_PICTURE_WIDTH) / step);

    // The windows draw over the ones under them, so what is out of the strip has to be cut
    UI_set_scissor(x, y - UI_PICTURE_BORDER, width, UI_PICTURE_HEIGHT + UI_PICTURE_BORDER * 2.0f + UI_PICTURE_TIME_HEIGHT);

    for (int i = -before; i <= after && i + before < UI_PICTURES_COUNT; i++)
    {
        const float picture_x = cursor_x + (float)i * step;
        const int second = cursor_second + i;
        const bool exists = active && second >= 0 && second <= last_second;
        if (!exists)
        {
            if (!active)
            {
                UI_picture_render_empty(picture_x, y);
            }
            continue;
        }

        char time[TIME_SIZE];
        format_time(time, (uint32_t)second * FRAMES_PER_SECOND, false);
        UI_picture_render(&pictures, (uint32_t)second, Rzx_pictures_version, Rzx_get_picture((uint32_t)second), i, time, picture_x, y);

        seconds[i + before] = (uint32_t)second;
        if (can_move() && UI_is_mouse_over(window, fmaxf(picture_x, x), y, fminf(picture_x + UI_PICTURE_WIDTH, x + width) - fmaxf(picture_x, x), UI_PICTURE_HEIGHT))
        {
            UI_set_hover(&seconds[i + before], picture_click);
        }
    }

    glDisable(GL_SCISSOR_TEST);

    if (can_move() && UI_is_mouse_over(window, x, y, width, UI_PICTURE_HEIGHT))
    {
        void* sender = UI_hover_sender;
        UI_set_hover_wheel(sender, pictures_wheel);
    }
}
#pragma endregion

#pragma region Bar
static bool bar_dragging = false;
static bool bar_drag_started = false;
static int bar_mouse_x;
static int bar_bookmark = -1; // The one under the mouse

static void bar_click(void)
{
    bar_dragging = true;
    bar_drag_started = true;
    bar_mouse_x = UI_mouse_x;
}

static uint32_t get_bar_frame(float x, float width, int mouse_x)
{
    const float position = fminf(fmaxf(((float)mouse_x - x) / width, 0.0f), 1.0f);
    return (uint32_t)((double)position * total_frames());
}

static void update_bar_dragging(float x, float width)
{
    if (!bar_dragging)
    {
        return;
    }

    if (!can_move())
    {
        bar_dragging = false;
        return;
    }

    // The click is handled even if the button is already released, so a quick tap isn't lost
    if (bar_drag_started)
    {
        bar_drag_started = false;
        if (bar_bookmark >= 0 && bar_bookmark < Rzx_bookmark_count())
        {
            Main_go_to_rzx_bookmark(bar_bookmark);
        }
        else
        {
            Main_seek_rzx(get_bar_frame(x, width, bar_mouse_x));
        }
    }

    if (!UI_mouse_button_pressed[0])
    {
        bar_dragging = false;
        return;
    }

    if (UI_mouse_x != bar_mouse_x)
    {
        bar_mouse_x = UI_mouse_x;
        Main_seek_rzx(get_bar_frame(x, width, bar_mouse_x));
    }
}

// The parts where the playback can go at once are lighter: the ones already played, and the ones with states in the file
static void render_ready_parts(float x, float y, float width, uint32_t total)
{
    const uint32_t second_count = (total + FRAMES_PER_SECOND - 1) / FRAMES_PER_SECOND;
    uint32_t start = 0;
    while (start < second_count)
    {
        if (!Rzx_is_second_ready(start))
        {
            start++;
            continue;
        }

        uint32_t end = start + 1;
        while (end < second_count && Rzx_is_second_ready(end))
        {
            end++;
        }

        const float left = roundf(width * (float)start * FRAMES_PER_SECOND / (float)total);
        const float right = roundf(fminf(width * (float)end * FRAMES_PER_SECOND / (float)total, width));
        UI_rect_fill(x + left, y, fmaxf(right - left, 1.0f), BAR_HEIGHT, BAR_CORNER_SIZE, UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR);
        start = end;
    }
}

static void render_bar(const UI_Window* window, float x, float y, float width)
{
    static char tooltip[64]; // The tooltip keeps the pointer

    update_bar_dragging(x, width);

    UI_rect_fill(x, y, width, BAR_HEIGHT, BAR_CORNER_SIZE, UI_theme_current->CONTROLS_BACKGROUND_COLOR);

    bar_bookmark = -1;
    const uint32_t total = total_frames();
    if (total == 0)
    {
        return;
    }

    render_ready_parts(x, y, width, total);

    const bool hover = UI_is_mouse_over(window, x, y - BAR_MARGIN, width, BAR_HEIGHT + BAR_MARGIN * 2.0f);
    float bookmark_distance = MARK_HOVER_DISTANCE;
    const int bookmark_count = Rzx_bookmark_count();
    for (int i = 0; i < bookmark_count; i++)
    {
        const Rzx_Bookmark bookmark = Rzx_get_bookmark(i);
        const float mark_x = x + roundf((width - MARK_WIDTH) * (float)bookmark.frame / (float)total);
        if (bookmark.type != RZX_BOOKMARK_START)
        {
            UI_rect_fill(mark_x, y + 2.0f, MARK_WIDTH, BAR_HEIGHT - 4.0f, 0.0f, UI_theme_current->CONTROLS_HOVER_TEXT_COLOR);
        }

        const float distance = fabsf((float)UI_mouse_x - mark_x);
        if (hover && distance < bookmark_distance)
        {
            bookmark_distance = distance;
            bar_bookmark = i;
        }
    }

    const float cursor_x = x + roundf((width - MARK_WIDTH) * (float)min(cursor_frame(), total) / (float)total);
    const float* cursor_color = Rzx_recording ? RECORD_COLOR : UI_theme_current->LIST_SELECTED_MARK_COLOR;
    UI_rect_fill(cursor_x, y - BAR_MARGIN, MARK_WIDTH, BAR_HEIGHT + BAR_MARGIN * 1.5f, 0.0f, cursor_color);
    for (int i = 0; i < CURSOR_HEAD_HEIGHT; i++)
    {
        const float side = (float)(CURSOR_HEAD_HEIGHT - 1 - i);
        UI_rect_fill(cursor_x - side, y - BAR_MARGIN + (float)i, MARK_WIDTH + side * 2.0f, 1.0f, 0.0f, cursor_color);
    }

    if (hover)
    {
        char time[TIME_SIZE];
        if (bar_bookmark >= 0)
        {
            const Rzx_Bookmark bookmark = Rzx_get_bookmark(bar_bookmark);
            format_time(time, bookmark.frame, false);
            snprintf(tooltip, sizeof(tooltip), "%s, %s", bookmark_name(bookmark.type), time);
        }
        else
        {
            format_time(time, get_bar_frame(x, width, UI_mouse_x), false);
            snprintf(tooltip, sizeof(tooltip), "%s", time);
        }

        if (can_move())
        {
            UI_set_hover(&bar_dragging, bar_click);
        }
        UI_set_tooltip(tooltip);
    }
}
#pragma endregion

static int previous_bookmark(void)
{
    // Going to a bookmark stops a few frames after it
    const uint32_t frame = cursor_frame();
    int index = Rzx_bookmark_count() - 1;
    while (index > 0 && Rzx_get_bookmark(index).frame + BOOKMARK_MARGIN_FRAMES >= frame)
    {
        index--;
    }

    return index;
}

// Or -1
static int next_bookmark(void)
{
    const uint32_t frame = cursor_frame();
    const int count = Rzx_bookmark_count();
    for (int i = 0; i < count; i++)
    {
        if (Rzx_get_bookmark(i).frame > frame)
        {
            return i;
        }
    }

    return -1;
}

static void button_previous_bookmark_click(void)
{
    Main_go_to_rzx_bookmark(previous_bookmark());
}

static void button_next_bookmark_click(void)
{
    const int index = next_bookmark();
    if (index >= 0)
    {
        Main_go_to_rzx_bookmark(index);
    }
}

static void button_previous_frame_click(void)
{
    const uint32_t frame = cursor_frame();
    Main_seek_rzx(frame > 0 ? frame - 1 : 0);
}

static void button_next_frame_click(void)
{
    Main_seek_rzx(cursor_frame() + 1);
}

// The height fits the contents, so only the width can be changed
static void update_height(UI_Window* window)
{
    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;

    info.content_height = UI_text_line_height() * INFO_LINE_COUNT;

    window->height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding + UI_text_line_height() * 2.0f + UI_theme_current->CONTROLS_MARGIN + UI_PICTURE_HEIGHT + UI_PICTURE_TIME_HEIGHT + BAR_MARGIN * 2.0f + BAR_HEIGHT + padding +
        UI_theme_current->TOOL_BUTTON_SIZE + padding + UI_theme_current->LIST_ROW_HEIGHT + (info.expanded ? info.content_height + UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f : 0.0f) + padding;
    window->min_height = window->height;
    window->max_height = window->height;
}

static void on_close(void)
{
    UI_window_save_layout(&UI_window_rzx_manager, &Settings_current.windows.rzx_manager);
}

static void button_open_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, FILE_TYPE_RZX, Main_play_rzx);
}

static void render_state(float x, float y, float width)
{
    char state[96] = "Stopped";
    char position[64] = "";
    char time[TIME_SIZE];
    char total[TIME_SIZE];
    format_time(total, total_frames(), false);

    if (Main_rzx_seeking)
    {
        format_time(time, Main_rzx_seek_target, false);
        snprintf(state, sizeof(state), "Going to %s  (%d %%)", time, (int)(Main_rzx_seek_progress * 100.0f));
        snprintf(position, sizeof(position), "Pause cancels it");
    }
    else if (Rzx_playing)
    {
        format_time(time, Rzx_frames_played, Main_paused);
        snprintf(state, sizeof(state), "%s  %s / %s%s", Main_paused ? "Paused" : "Playing", time, total, Rzx_take_over_pending ? " (starting to record)" : "");
        if (Main_rzx_waiting_key)
        {
            snprintf(state, sizeof(state), UI_TEXT_ICON_RECORD " %s  Press a key to record from here", time);
        }
        if (Main_paused)
        {
            snprintf(position, sizeof(position), "%sFrame %u of %u", Rzx_reviewing && Rzx_review_modified ? "Not saved.  " : "", Rzx_frames_played + 1, Rzx_frames_total);
        }
    }
    else if (Rzx_recording)
    {
        snprintf(state, sizeof(state), "%s  %s%s", Main_paused ? "Recording paused" : "Recording", total, Rzx_record_bookmark_pending ? " (adding a bookmark)" : "");
    }
    else if (Rzx_record_unsaved)
    {
        snprintf(state, sizeof(state), UI_TEXT_ICON_WARNING " Recording not saved");
    }

    UI_text_render(state, x, y, UI_theme_current->CONTROLS_HOVER_TEXT_COLOR);
    if (position[0])
    {
        UI_text_render(position, x + width - UI_text_width(position), y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    }
}

// The condition of a button and of its shortcut
static bool is_enabled(Shortcuts_Action action)
{
    switch (action)
    {
        case SHORTCUTS_ACTION_RZX_PLAY:
            return !Rzx_recording;

        case SHORTCUTS_ACTION_RZX_PREVIOUS_BOOKMARK:
            return can_move() && Rzx_bookmark_count() > 0;

        case SHORTCUTS_ACTION_RZX_PREVIOUS_FRAME:
            return can_move();

        case SHORTCUTS_ACTION_RZX_NEXT_FRAME:
            return can_move() && Rzx_playing && cursor_frame() + 1 < Rzx_frames_total;

        case SHORTCUTS_ACTION_RZX_NEXT_BOOKMARK:
            return can_move() && Rzx_playing && next_bookmark() >= 0;

        case SHORTCUTS_ACTION_RZX_RECORD:
            return !Rzx_recording && !Rzx_take_over_pending && !Main_rzx_seeking && !Main_rzx_waiting_key && Rzx_can_record_model(Model_current);

        case SHORTCUTS_ACTION_RZX_STOP:
            return Rzx_playing || Rzx_recording;

        case SHORTCUTS_ACTION_RZX_UNDO:
            return Rzx_can_undo_cut();

        case SHORTCUTS_ACTION_RZX_BOOKMARK:
            return Rzx_recording && Rzx_bookmark_count() > 0 && !Rzx_record_bookmark_pending;

        case SHORTCUTS_ACTION_RZX_FINISH:
            return Rzx_playing && !Rzx_take_over_pending;

        default:
            return true;
    }
}

static void(* const CLICKS[SHORTCUTS_ACTION_COUNT])(void) =
{
    [SHORTCUTS_ACTION_PAUSE]                 = UI_action_pause_resume,
    [SHORTCUTS_ACTION_RZX_PLAY]              = button_open_click,
    [SHORTCUTS_ACTION_RZX_PREVIOUS_BOOKMARK] = button_previous_bookmark_click,
    [SHORTCUTS_ACTION_RZX_PREVIOUS_FRAME]    = button_previous_frame_click,
    [SHORTCUTS_ACTION_RZX_NEXT_FRAME]        = button_next_frame_click,
    [SHORTCUTS_ACTION_RZX_NEXT_BOOKMARK]     = button_next_bookmark_click,
    [SHORTCUTS_ACTION_RZX_RECORD]            = UI_action_record_rzx,
    [SHORTCUTS_ACTION_RZX_STOP]              = UI_action_stop_rzx,
    [SHORTCUTS_ACTION_RZX_UNDO]              = Main_undo_rzx_cut,
    [SHORTCUTS_ACTION_RZX_BOOKMARK]          = Rzx_record_bookmark,
    [SHORTCUTS_ACTION_RZX_FINISH]            = UI_action_finish_rzx,
};

void UI_window_rzx_manager_run(Shortcuts_Action action)
{
    // A menu has paused the emulation, and it goes on when it's closed
    if (UI_modal_count || !is_enabled(action))
    {
        return;
    }

    CLICKS[action]();

    if (action == SHORTCUTS_ACTION_RZX_BOOKMARK && Rzx_record_bookmark_pending)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_BOOKMARK);
    }
    else if (action == SHORTCUTS_ACTION_RZX_PREVIOUS_BOOKMARK || action == SHORTCUTS_ACTION_RZX_NEXT_BOOKMARK || action == SHORTCUTS_ACTION_RZX_UNDO)
    {
        UI_window_rzx_manager_show(); // To see where it goes
    }
}

static void render_button(const UI_Window* window, const char* icon, const char* tooltip, Shortcuts_Action action, float* x, float y)
{
    UI_tool_button_render(window, &(UI_Button){ .text = icon, .flags = (uint16_t)(UI_SMALL_BUTTON | (is_enabled(action) ? 0 : UI_BUTTON_DISABLED)), .click = CLICKS[action] }, tooltip, x, &y);
    *x += UI_theme_current->TOOL_BUTTON_MARGIN;
}

static void render_buttons(const UI_Window* window, float x, float y)
{
    const float group_margin = BUTTON_GROUP_MARGIN - UI_theme_current->TOOL_BUTTON_MARGIN;

    render_button(window, UI_TEXT_ICON_FOLDER_OPEN, "Play a recording", SHORTCUTS_ACTION_RZX_PLAY, &x, y);
    x += group_margin;

    render_button(window, UI_TEXT_ICON_REWIND, "Previous bookmark", SHORTCUTS_ACTION_RZX_PREVIOUS_BOOKMARK, &x, y);
    render_button(window, UI_TEXT_ICON_PREVIOUS_FRAME, "Previous frame", SHORTCUTS_ACTION_RZX_PREVIOUS_FRAME, &x, y);
    render_button(window, Main_paused && !Main_rzx_seeking ? UI_TEXT_ICON_PLAY : UI_TEXT_ICON_PAUSE, "Pause / Resume", SHORTCUTS_ACTION_PAUSE, &x, y);
    render_button(window, UI_TEXT_ICON_NEXT_FRAME, "Next frame", SHORTCUTS_ACTION_RZX_NEXT_FRAME, &x, y);
    render_button(window, UI_TEXT_ICON_FORWARD, "Next bookmark", SHORTCUTS_ACTION_RZX_NEXT_BOOKMARK, &x, y);
    x += group_margin;

    if (!Rzx_can_record_model(Model_current) && UI_is_mouse_over(window, x, y, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE))
    {
        UI_set_tooltip(Model_is_custom(Model_current) ? "The custom models can't be recorded" : Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID ? "The Inves Spectrum+ can't be recorded" : "The Spectrum can't be recorded with the DivMMC");
    }
    render_button(window, UI_TEXT_ICON_RECORD, Rzx_playing ? "Record from this point" : "Record", SHORTCUTS_ACTION_RZX_RECORD, &x, y);
    render_button(window, UI_TEXT_ICON_STOP, Rzx_recording ? "Stop and save the recording" : Rzx_reviewing ? (Rzx_review_modified ? "Save the recording" : "Close the recording") : "Stop", SHORTCUTS_ACTION_RZX_STOP, &x, y);
    render_button(window, UI_TEXT_ICON_UNDO, Rzx_cut_undone ? "Redo: go back to what you recorded last" : "Undo: bring back what was here before recording from the middle", SHORTCUTS_ACTION_RZX_UNDO, &x, y);
    x += group_margin;

    render_button(window, UI_TEXT_ICON_BOOKMARK, "Insert a bookmark", SHORTCUTS_ACTION_RZX_BOOKMARK, &x, y);
    render_button(window, UI_TEXT_ICON_SAVE, "Finish: save a small copy, without bookmarks, to share", SHORTCUTS_ACTION_RZX_FINISH, &x, y);

    // Only while the last recording could not be written
    if (Rzx_record_unsaved)
    {
        UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_MEMORY, .flags = UI_SMALL_BUTTON, .click = UI_action_save_rzx }, "Save the recording", &x, &y);
    }
}

static void render(UI_Window* window)
{
    update_height(window);

    if (!UI_window_render(window))
    {
        return;
    }

    const float width = window->width - 2.0f * UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render_trim(Main_rzx_name[0] ? Main_rzx_name : "(No recording)", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR, width);
    y += UI_text_line_height();

    render_state(x, y, width);
    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;

    render_pictures(window, x, y, width);
    y += UI_PICTURE_HEIGHT + UI_PICTURE_TIME_HEIGHT + BAR_MARGIN * 2.0f;

    render_bar(window, x, y, width);
    y += BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    render_buttons(window, x, y);
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->WINDOW_CLIENT_PADDING;

    info.width = width;
    UI_collapsible_render(window, &info, &x, &y);
}

UI_Window UI_window_rzx_manager =
{
    "RZX Recording manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    560.0f, 0.0f, 1200.0f, 0.0f
};

void UI_window_rzx_manager_open(void)
{
    info.expanded = Settings_current.windows.rzx_info_expanded;
    bar_dragging = false;
    update_height(&UI_window_rzx_manager);

    if (!UI_window_restore_layout(&UI_window_rzx_manager, &Settings_current.windows.rzx_manager))
    {
        UI_window_rzx_manager.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    }

    UI_window_open(&UI_window_rzx_manager);
}

bool UI_window_rzx_manager_arrow_key(bool forward)
{
    // While it waits for a key to record, they are keys of the game
    if (!Main_paused || Main_rzx_waiting_key || !can_move() || UI_window_find_index(&UI_window_rzx_manager) == -1)
    {
        return false;
    }

    // There's nothing after the end of a recording in progress
    if (Rzx_playing || !forward)
    {
        move_one_picture(forward);
        UI_window_rzx_manager_show();
    }
    return true;
}

void UI_window_rzx_manager_clean_up(void)
{
    UI_pictures_clean_up(&pictures);
}

void UI_window_rzx_manager_show(void)
{
    if (UI_modal_count)
    {
        return;
    }

    if (UI_window_find_index(&UI_window_rzx_manager) == -1)
    {
        UI_window_rzx_manager_open();
    }
    else
    {
        UI_window_open(&UI_window_rzx_manager);
    }
}
