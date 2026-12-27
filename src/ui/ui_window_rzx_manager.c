#include "ui_window_rzx_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"
#include "main.h"
#include "models.h"
#include "rzx.h"
#include "str.h"
#include "ui_actions.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_check.h"
#include "ui_rect.h"
#include "ui_collapsible.h"
#include "ui_table.h"
#include "ui_window_open_file.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define INFO_LINE_COUNT   4
#define INFO_LABEL_WIDTH  80.0f
#define FRAMES_PER_SECOND 50
#define TABLE_VISIBLE_ROWS 5
#define TIME_COLUMN_WIDTH 80.0f
#define ROLLBACK_MIN_FRAMES (2 * FRAMES_PER_SECOND)

enum
{
    COLUMN_TIME,
    COLUMN_BOOKMARK,
    COLUMN_COUNT
};

static UI_TableColumn columns[COLUMN_COUNT] =
{
    { "Time", TIME_COLUMN_WIDTH, 0 },
    { "Bookmark", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH }
};

static UI_Table table =
{
    0.0f, 0.0f, 0, COLUMN_COUNT, columns
};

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

static int reached_id = -1; // The bookmark that the playback reached last

static const char* bookmark_name(Rzx_BookmarkType type)
{
    switch (type)
    {
        case RZX_BOOKMARK_START:     return "Start of the recording";
        case RZX_BOOKMARK_BREAK:     return "Reset or load";
        case RZX_BOOKMARK_TAKE_OVER: return "Recorded from here";
        case RZX_BOOKMARK_AUTOMATIC: return "Automatic";
        default:                     return "Bookmark";
    }
}

static bool add_row(int index)
{
    const Rzx_Bookmark bookmark = Rzx_get_bookmark(index);
    const uint32_t seconds = bookmark.frame / FRAMES_PER_SECOND;

    UI_TableRow* row = &table.rows[table.row_count];
    row->id = bookmark.id;
    row->dimmed = bookmark.type == RZX_BOOKMARK_AUTOMATIC;
    row->column_values = calloc(COLUMN_COUNT, sizeof(char*));
    if (row->column_values == NULL)
    {
        return false;
    }

    row->column_values[COLUMN_TIME] = string_format("%u:%02u", seconds / 60, seconds % 60);
    row->column_values[COLUMN_BOOKMARK] = string_copy(bookmark_name(bookmark.type));
    table.row_count++;
    return row->column_values[COLUMN_TIME] != NULL && row->column_values[COLUMN_BOOKMARK] != NULL;
}

static bool bookmarks_changed(int count)
{
    if (count != table.row_count)
    {
        return true;
    }

    for (int i = 0; i < count; i++)
    {
        if (table.rows[i].id != Rzx_get_bookmark(i).id)
        {
            return true;
        }
    }

    return false;
}

// The bookmarks of the recording that plays, or of the one in progress. A new one is selected and shown, but an automatic one only if the last one was: otherwise
// the list would move every few seconds while the user looks for another.
static void update_table(void)
{
    const int count = Rzx_bookmark_count();
    if (!bookmarks_changed(count))
    {
        return;
    }

    const UI_Scrollbar scrollbar = table.vertical_scrollbar;
    const int selected_id = table.selected_row_id;
    const bool at_end = scrollbar.client_size <= scrollbar.parent_size || scrollbar.thumb_position + scrollbar.thumb_size >= scrollbar.track_size - 1.0f;
    const bool last_selected = table.row_count == 0 || table.rows[table.row_count - 1].id == selected_id;

    UI_table_clean_up(&table);
    if (count == 0)
    {
        return;
    }

    table.rows = calloc(count, sizeof(UI_TableRow));
    if (table.rows == NULL)
    {
        return;
    }

    for (int i = 0; i < count; i++)
    {
        if (!add_row(i))
        {
            UI_table_clean_up(&table);
            return;
        }
    }

    if (Rzx_playing)
    {
        reached_id = -1;
        return;
    }

    table.vertical_scrollbar.thumb_position = scrollbar.thumb_position;

    const Rzx_Bookmark last = Rzx_get_bookmark(count - 1);
    if (last.type != RZX_BOOKMARK_AUTOMATIC || (at_end && last_selected))
    {
        UI_table_select_row(&table, last.id);
        return;
    }

    for (int i = 0; i < count; i++)
    {
        if (table.rows[i].id == selected_id)
        {
            table.selected_row_id = selected_id;
            table.selected_row_index = i + 1;
        }
    }
}

// While playing, the selected row is the last bookmark reached, unless the user selects another
static void select_reached_bookmark(void)
{
    const int index = Rzx_playing ? Rzx_playback_bookmark() : -1;
    if (index < 0)
    {
        return;
    }

    const int id = Rzx_get_bookmark(index).id;
    if (id != reached_id)
    {
        if (reached_id == -1 || table.selected_row_id == reached_id)
        {
            UI_table_select_row(&table, id);
        }
        reached_id = id;
    }
}

static void go_to_bookmark(int index)
{
    if (Rzx_playing)
    {
        Rzx_playback_jump(index);
        Main_set_paused(false);
        return;
    }

    if (Rzx_record_rollback(index))
    {
        Main_set_paused(false);
    }
}

static void go_to_bookmark_id(int id)
{
    for (int i = 0; i < Rzx_bookmark_count(); i++)
    {
        if (Rzx_get_bookmark(i).id == id)
        {
            go_to_bookmark(i);
            return;
        }
    }
}

// Goes back to the last bookmark. If it has just been made or reached, to the one before, so clicking again goes further back (while
// recording, only if it's automatic: going back further than a manual one would lose it).
static void button_rollback_click(void)
{
    int index = Rzx_playing ? Rzx_playback_bookmark() : Rzx_bookmark_count() - 1;
    if (index > 0)
    {
        const Rzx_Bookmark last = Rzx_get_bookmark(index);
        const uint32_t frame = Rzx_playing ? Rzx_frames_played : Rzx_frames_recorded;
        if ((Rzx_playing || last.type == RZX_BOOKMARK_AUTOMATIC) && frame - last.frame < ROLLBACK_MIN_FRAMES)
        {
            index--;
        }
    }

    go_to_bookmark(index);
}

static void automatic_bookmarks_click(void)
{
    Settings_current.devices.rzx_automatic_bookmarks = !Settings_current.devices.rzx_automatic_bookmarks;
}

// The height fits the contents, so only the width can be changed
static void update_height(UI_Window* window)
{
    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;

    info.content_height = UI_text_line_height() * INFO_LINE_COUNT;
    table.height = UI_theme_current->LIST_ROW_HEIGHT * (TABLE_VISIBLE_ROWS + 1) + 2.0f;

    window->height = UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding + UI_text_line_height() * 2.0f + UI_theme_current->TOOL_BUTTON_MARGIN + UI_PROGRESS_BAR_HEIGHT + UI_theme_current->CONTROLS_MARGIN +
        UI_theme_current->TOOL_BUTTON_SIZE + padding + table.height + UI_theme_current->CONTROLS_MARGIN + UI_theme_current->TOOL_BUTTON_SIZE + padding + UI_theme_current->LIST_ROW_HEIGHT + (info.expanded ? info.content_height + UI_theme_current->LIST_ROW_LEFT_PADDING * 2.0f : 0.0f) + padding;
    window->min_height = window->height;
    window->max_height = window->height;
}

static void on_close(void)
{
    UI_window_save_layout(&UI_window_rzx_manager, &Settings_current.windows.rzx_manager);
}

static void button_open_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, UI_FILE_FILTER_RZX, Main_play_rzx);
}

static void render_state(float x, float y)
{
    char state[64] = "Stopped";

    if (Rzx_playing)
    {
        const uint32_t played = Rzx_frames_played / FRAMES_PER_SECOND;
        const uint32_t total = Rzx_frames_total / FRAMES_PER_SECOND;
        snprintf(state, sizeof(state), "Playing %u:%02u / %u:%02u%s", played / 60, played % 60, total / 60, total % 60, Rzx_take_over_pending ? " (starting to record)" : "");
    }
    else if (Rzx_recording)
    {
        const uint32_t recorded = Rzx_frames_recorded / FRAMES_PER_SECOND;
        snprintf(state, sizeof(state), "Recording %u:%02u%s", recorded / 60, recorded % 60, Rzx_record_bookmark_pending ? " (adding a bookmark)" : "");
    }
    else if (Rzx_record_unsaved)
    {
        snprintf(state, sizeof(state), UI_TEXT_ICON_WARNING " Recording not saved");
    }

    UI_text_render(state, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
}

static void render(UI_Window* window)
{
    if (table.row_clicked_count)
    {
        const bool double_click = table.row_clicked_count == 2;
        table.row_clicked_count = 0;
        if (double_click)
        {
            go_to_bookmark_id(table.selected_row_id);
        }
    }

    update_table();
    select_reached_bookmark();
    update_height(window);

    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float width = window->width - 2.0f * UI_theme_current->WINDOW_CLIENT_PADDING;
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render_trim(Main_rzx_name[0] ? Main_rzx_name : "(No recording)", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR, width);
    y += UI_text_line_height();

    render_state(x, y);
    y += UI_text_line_height() + UI_theme_current->TOOL_BUTTON_MARGIN;

    // Empty while nothing plays
    UI_rect_render_progress(x, y, width, Rzx_playing && Rzx_frames_total ? (float)Rzx_frames_played / (float)Rzx_frames_total : 0.0f);
    y += UI_PROGRESS_BAR_HEIGHT + UI_theme_current->CONTROLS_MARGIN;

    const bool active = Rzx_playing || Rzx_recording;
    const bool can_record = Rzx_can_record_model(Model_current);

    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = (uint16_t)(UI_SMALL_BUTTON | (Rzx_recording ? UI_BUTTON_DISABLED : 0)), .click = button_open_click }, "Play a recording", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    if (!can_record && UI_is_mouse_over(window, x, y, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE))
    {
        UI_set_tooltip(Model_is_custom(Model_current) ? "The custom models can't be recorded" : "The Inves Spectrum+ can't be recorded");
    }
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_RECORD, .flags = (uint16_t)(UI_SMALL_BUTTON | (Rzx_recording || Rzx_take_over_pending || !can_record ? UI_BUTTON_DISABLED : 0)), .click = UI_action_record_rzx }, Rzx_playing ? "Record from this point" : "Record", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_STOP, .flags = (uint16_t)(UI_SMALL_BUTTON | (active ? 0 : UI_BUTTON_DISABLED)), .click = UI_action_stop_rzx }, Rzx_recording ? "Stop and save the recording" : "Stop", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = Main_paused ? UI_TEXT_ICON_PLAY : UI_TEXT_ICON_PAUSE, .flags = UI_SMALL_BUTTON, .click = UI_action_pause_resume }, "Pause / Resume", &x, &y);

    const bool has_bookmarks = Rzx_bookmark_count() > 0;

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_BOOKMARK, .flags = (uint16_t)(UI_SMALL_BUTTON | (Rzx_recording && has_bookmarks && !Rzx_record_bookmark_pending ? 0 : UI_BUTTON_DISABLED)), .click = Rzx_record_bookmark }, "Insert a bookmark", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_REWIND, .flags = (uint16_t)(UI_SMALL_BUTTON | (has_bookmarks ? 0 : UI_BUTTON_DISABLED)), .click = button_rollback_click }, "Go back to the last bookmark", &x, &y);

    // Only while the last recording could not be written
    if (Rzx_record_unsaved)
    {
        x += UI_theme_current->TOOL_BUTTON_MARGIN;
        UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_MEMORY, .flags = UI_SMALL_BUTTON, .click = UI_action_save_rzx }, "Save the recording", &x, &y);
    }

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float table_y = y;
    table.width = width;
    UI_table_render(window, &table, &x, &y);

    x = left_x;
    y = table_y + table.height + UI_theme_current->CONTROLS_MARGIN;
    const float check_y = y;
    if (UI_check_render(window, &(UI_Check){ "Automatic bookmarks", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, Settings_current.devices.rzx_automatic_bookmarks, automatic_bookmarks_click }, &x, &y))
    {
        UI_set_tooltip("One every 5 seconds. Fewer are kept the older they are");
    }

    x = left_x;
    y = check_y + UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->WINDOW_CLIENT_PADDING;
    info.width = width;
    UI_collapsible_render(window, &info, &x, &y);
}

UI_Window UI_window_rzx_manager =
{
    "RZX Recording manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 0.0f, 800.0f, 0.0f
};

void UI_window_rzx_manager_open(void)
{
    info.expanded = Settings_current.windows.rzx_info_expanded;
    table.row_clicked_count = 0; // A click not used before the window closed
    update_height(&UI_window_rzx_manager);

    if (!UI_window_restore_layout(&UI_window_rzx_manager, &Settings_current.windows.rzx_manager))
    {
        UI_window_rzx_manager.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    }

    UI_window_open(&UI_window_rzx_manager);
}

void UI_window_rzx_manager_clean_up(void)
{
    UI_table_clean_up(&table);
}

void UI_window_rzx_manager_show(void)
{
    if (!UI_modal_count && UI_window_find_index(&UI_window_rzx_manager) == -1)
    {
        UI_window_rzx_manager_open();
    }
}
