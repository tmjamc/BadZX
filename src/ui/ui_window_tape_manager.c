#include "ui_window_tape_manager.h"

#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include "tape.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "settings.h"
#include "paths.h"
#include "str.h"
#include "jobs.h"
#include "ui_text.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_button.h"
#include "ui_check.h"
#include "ui_collapsible.h"
#include "ui_list.h"
#include "ui_table.h"
#include "ui_actions.h"
#include "ui_window_open_file.h"
#include "ui_window_notification.h"
#include "models.h"
#include "snapshot.h"
#include "spectrum.h"
#include "rzx.h"
#include "resources.h"
#include "main.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ROM_HEADER_TYPE_BYTES 3

#define MESSAGE_TAPE_NOT_LOADED UI_TEXT_ICON_WARNING " Tape not loaded."
#define MESSAGE_TAPE_ONLY_INSERTED UI_TEXT_ICON_TAPE " Tape inserted." UI_TEXT_DETAIL "Auto load needs the original ROMs."
#define MESSAGE_TAPE_CONVERTED UI_TEXT_ICON_TAPE " Tape inserted." UI_TEXT_DETAIL "The recording has been converted."

enum
{
    SPEED_NORMAL  = 0,
    SPEED_FAST    = 1,
    SPEED_FASTEST = 2,
    SPEED_COUNT
};

enum
{
    COLUMN_DESCRIPTION = 0,
    COLUMN_SIZE        = 1,
    COLUMN_COUNT
};

typedef struct
{
    char* file_name;
    Tape_Image* image;
    Tape_LoadResult result;
    bool is_wav;
} TapeJob;

static const char* const speed_options[SPEED_COUNT] = { "Normal" , "Fast", "Fastest" };
static const char* const speed_tooltips[SPEED_COUNT] =
{
    "The tape loads at its real speed.",
    "The emulation runs as fast as it can while the tape loads.",
    "Same as fast, plus the blocks read by the ROM load instantly.\nUseful for some demos."
};

static UI_TableColumn columns[COLUMN_COUNT] =
{
    {"Description", 0.0f, UI_TABLE_COLUMN_AUTO_WIDTH },
    {"Size", 48.0f, UI_TABLE_COLUMN_ALIGN_RIGHT }
};

static UI_Table table =
{
    0.0f, 0.0f, 0, COLUMN_COUNT, columns
};

static UI_List speed_list =
{
    "Loading speed", 248.0f, 0.0f, UI_LIST_AUTO_HEIGHT | UI_LIST_SHOW_SELECTION, SPEED_COUNT, speed_options, speed_tooltips
};

static int shown_block_index = -1;

static Tape_ArchiveText archive_texts[TAPE_ARCHIVE_TEXT_MAX];
static int archive_text_count = 0;
static int archive_line_count = 0;

static void render_archive_info(const UI_Window* parent_window, float x, float y, float width);
static void archive_info_expanded_changed(void);

static UI_Collapsible archive_info =
{
    "Archive info", 0.0f, 0.0f, false, render_archive_info, archive_info_expanded_changed
};

static void archive_info_expanded_changed(void)
{
    static float spare_height = 0.0f; // What the last collapse left to the table

    Settings_current.devices.tape_archive_info_expanded = archive_info.expanded;

    // Collapsing doesn't change the height of the window, and expanding again only adds what doesn't fit in that space
    if (!archive_info.expanded)
    {
        spare_height = archive_info.content_height;
        return;
    }

    UI_window_tape_manager.height += max(archive_info.content_height - spare_height, 0.0f);
    UI_window_tape_manager.height = min(UI_window_tape_manager.height, UI_window_tape_manager.max_height);
    spare_height = 0.0f;
}

static void speed_list_click(void)
{
    Settings_current.devices.tape_instant_loading = speed_list.selected_index == SPEED_FASTEST;
    Settings_current.devices.tape_fast_loading = speed_list.selected_index >= SPEED_FAST;

    if (speed_list.selected_index == SPEED_FASTEST)
    {
        Settings_current.devices.tape_auto_start_stop = true;
    }
}

// Each text in its own rows, after the widest label
static void render_archive_info(const UI_Window* parent_window, float x, float y, float width)
{
    (void)parent_window;

    float label_width = 0.0f;
    for (int i = 0; i < archive_text_count; i++)
    {
        const float w = (float)UI_text_width(archive_texts[i].label);
        label_width = w > label_width ? w : label_width;
    }
    label_width += UI_theme_current->CONTROLS_MARGIN;

    char line[TAPE_ARCHIVE_TEXT_SIZE];
    for (int i = 0; i < archive_text_count; i++)
    {
        UI_text_render(archive_texts[i].label, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

        const char* text = archive_texts[i].text;
        do
        {
            const char* end = strchr(text, '\n');
            const size_t length = end != NULL ? (size_t)(end - text) : strlen(text);
            memcpy(line, text, length);
            line[length] = '\0';
            UI_text_render_trim(line, x + label_width, y, UI_theme_current->CONTROLS_TEXT_COLOR, width - label_width);
            y += UI_text_line_height();
            text = end != NULL ? end + 1 : NULL;
        }
        while (text != NULL);
    }
}

static void fill_archive_info(void)
{
    archive_text_count = 0;
    archive_line_count = 0;

    for (int i = 0; i < Tape_block_count; i++)
    {
        archive_text_count += Tape_read_archive_info(&Tape_blocks[i], archive_texts + archive_text_count, TAPE_ARCHIVE_TEXT_MAX - archive_text_count);
    }

    for (int i = 0; i < archive_text_count; i++)
    {
        archive_line_count += 1 + string_count_char_occurrences(archive_texts[i].text, '\n');
    }
}

static bool plays(const Tape_Block* block)
{
    switch (block->type)
    {
        case TAPE_BLOCK_STANDARD:
        case TAPE_BLOCK_TURBO:
        case TAPE_BLOCK_PURE_TONE:
        case TAPE_BLOCK_PULSE_SEQUENCE:
        case TAPE_BLOCK_PURE_DATA:
        case TAPE_BLOCK_DIRECT_RECORDING:
        case TAPE_BLOCK_CSW_RECORDING:
        case TAPE_BLOCK_GENERALIZED_DATA:
        case TAPE_BLOCK_PAUSE:
        case TAPE_BLOCK_STOP_48K:
            return true;

        default:
            return false;
    }
}

static uint32_t group_size(int group_start)
{
    uint32_t size = 0;
    for (int i = group_start + 1; i < Tape_block_count && Tape_blocks[i].type != TAPE_BLOCK_GROUP_END; i++)
    {
        if (Tape_block_loads_bytes(&Tape_blocks[i]))
        {
            size += Tape_blocks[i].data_length;
        }
    }
    return size;
}

static bool add_row(int block_index, bool summary, uint32_t size)
{
    const Tape_Block* block = &Tape_blocks[block_index];
    UI_TableRow* row = &table.rows[table.row_count];

    row->id = block_index;
    row->dimmed = !summary && !plays(block);
    row->column_values = calloc(COLUMN_COUNT, sizeof(char*));
    if (row->column_values == NULL)
    {
        return false;
    }

    row->column_values[COLUMN_DESCRIPTION] = string_copy(block->description);
    row->column_values[COLUMN_SIZE] = size ? string_format("%u", (unsigned)size) : string_copy("");
    table.row_count++;
    return row->column_values[COLUMN_DESCRIPTION] != NULL && row->column_values[COLUMN_SIZE] != NULL;
}

static void fill_table(void)
{
    UI_table_clean_up(&table);
    shown_block_index = -1;
    fill_archive_info();

    if (Tape_block_count == 0)
    {
        return;
    }

    table.rows = calloc(Tape_block_count, sizeof(UI_TableRow));
    if (table.rows == NULL)
    {
        return;
    }

    const bool expanded = Settings_current.devices.tape_expand_blocks;
    bool in_group = false;
    bool in_loop = false;

    for (int i = 0; i < Tape_block_count; i++)
    {
        // Its texts are shown above the table
        if (Tape_blocks[i].type == TAPE_BLOCK_ARCHIVE_INFO)
        {
            continue;
        }

        if (!expanded)
        {
            const Tape_BlockType type = Tape_blocks[i].type;
            if (type == TAPE_BLOCK_LOOP_START || type == TAPE_BLOCK_LOOP_END || type == TAPE_BLOCK_GROUP_END)
            {
                in_loop = type == TAPE_BLOCK_LOOP_START ? true : type == TAPE_BLOCK_LOOP_END ? false : in_loop;
                in_group = type == TAPE_BLOCK_GROUP_END ? false : in_group;
                continue;
            }
            if ((in_group || in_loop) && type != TAPE_BLOCK_GROUP_START)
            {
                continue;
            }
            if (type == TAPE_BLOCK_GROUP_START)
            {
                in_group = true;
            }
        }

        const bool group_row = !expanded && Tape_blocks[i].type == TAPE_BLOCK_GROUP_START;
        uint32_t size = group_row ? group_size(i) : Tape_block_loads_bytes(&Tape_blocks[i]) ? Tape_blocks[i].data_length : 0;
        const bool header_and_data = !expanded && i + 1 < Tape_block_count && Tape_block_is_rom_loader_header(&Tape_blocks[i]) && Tape_block_is_rom_loader_data(&Tape_blocks[i + 1]);
        if (header_and_data)
        {
            size = Tape_blocks[i + 1].data_length - 2;
        }

        if (!add_row(i, group_row, size))
        {
            UI_table_clean_up(&table);
            return;
        }

        // The data block is in the header's row
        if (header_and_data)
        {
            i++;
        }
    }
}

// The tape block where the player is, or the last one it played when the tape has finished. -1 if nothing in the tape plays (only texts)
static int get_playing_block_index(void)
{
    if (Tape_player_block_count == 0)
    {
        return -1;
    }

    return Tape_player_blocks[min(Tape_player_block_index, Tape_player_block_count - 1)].block_index;
}

// Returns the row that shows a tape block, or -1. A collapsed row also shows the blocks after it, up to the next row
static int find_block_row(int block_index)
{
    int row = -1;
    for (int i = 0; i < table.row_count && table.rows[i].id <= block_index; i++)
    {
        row = i;
    }

    return row;
}

static void select_playing_row(void)
{
    const int block_index = get_playing_block_index();
    if (block_index == shown_block_index)
    {
        return;
    }
    shown_block_index = block_index;

    const int row = find_block_row(block_index);
    if (row >= 0)
    {
        UI_table_select_row(&table, table.rows[row].id);
    }
}

static void button_beta_open_click(void)
{
    UI_window_open_file_open(UI_OPEN_FILE_MODE_OPEN, UI_FILE_FILTER_TAPE, UI_window_tape_manager_open_file);
}

static void auto_start_stop_click(void)
{
    if (Settings_current.devices.tape_auto_start_stop && Settings_current.devices.tape_instant_loading)
    {
        speed_list.selected_index = SPEED_FAST;
        speed_list_click();
    }
    Settings_current.devices.tape_auto_start_stop = !Settings_current.devices.tape_auto_start_stop;
}

static void fast_loading_mute_click(void)
{
    Settings_current.devices.tape_fast_loading_mute = !Settings_current.devices.tape_fast_loading_mute;
}

static void expand_blocks_click(void)
{
    Settings_current.devices.tape_expand_blocks = !Settings_current.devices.tape_expand_blocks;
    fill_table();
}

static void button_play_stop_click(void)
{
    if (Settings_current.devices.tape_auto_start_stop)
    {
        auto_start_stop_click();
    }

    if (Tape_player_is_playing)
    {
        Tape_player_stop();
    }
    else
    {
        Tape_player_set_index(table.selected_row_id);
        Tape_player_play(true);
    }
}

static void button_rewind_click(void)
{
    Tape_player_stop();
    Tape_player_set_index(0);
}

static void button_beta_eject_click(void)
{
    Tape_eject();
    Tape_saver_set_file("", false);
    fill_table();
}

static void tape_work(void* data)
{
    TapeJob* job = data;
    job->image = Tape_read_file(job->file_name, &job->result);
}

static int auto_load_resource_id; // Kept while it asks about the recording in progress, with the model
static int auto_load_model;
static int converting_count = 0;    // The .wav files that are being converted
static bool waiting_for_wav = false; // The snapshot is loaded, and the Spectrum waits for the tape

// Returns 0 if the model has no snapshot
static int get_auto_load_resource(int choice, bool code)
{
    switch (Model_choice_id(choice))
    {
        case MODEL_ZX_SPECTRUM_16K_ID:
            return code ? IDR_SNAPSHOT_16K_LOAD_CODE : IDR_SNAPSHOT_16K_LOAD;

        case MODEL_ZX_SPECTRUM_48K_ID:
            return code ? IDR_SNAPSHOT_48K_LOAD_CODE : IDR_SNAPSHOT_48K_LOAD;

        case MODEL_ZX_SPECTRUM_128K_ID:
            return code ? IDR_SNAPSHOT_128K_LOAD_CODE : IDR_SNAPSHOT_128K_LOAD;

        case MODEL_ZX_SPECTRUM_128K_PLUS2_ID:
            return code ? IDR_SNAPSHOT_128K_P2_LOAD_CODE : IDR_SNAPSHOT_128K_P2_LOAD;

        case MODEL_ZX_SPECTRUM_128K_PLUS2A_ID:
            return code ? IDR_SNAPSHOT_128K_P2A_LOAD_CODE : IDR_SNAPSHOT_128K_P2A_LOAD;

        case MODEL_ZX_SPECTRUM_128K_PLUS3_ID:
            return code ? IDR_SNAPSHOT_128K_P3_LOAD_CODE : IDR_SNAPSHOT_128K_P3_LOAD;

        case MODEL_INVES_SPECTRUM_PLUS_ID:
            return code ? IDR_SNAPSHOT_INVES_LOAD_CODE : IDR_SNAPSHOT_INVES_LOAD;

        case MODEL_PENTAGON_128K_ID:
            return code ? IDR_SNAPSHOT_128K_PENTAGON_LOAD_CODE : IDR_SNAPSHOT_128K_PENTAGON_LOAD;

        default:
            return 0;
    }
}

static void apply_auto_load(void)
{
    if (!Model_set_choice(auto_load_model))
    {
        UI_action_show_rom_error();
        return;
    }

    // The snapshots of the Inves are saved as 48K because the format has no code for it, and the ones of a custom model are of its base
    if (!Snapshot_z80_apply_resource(auto_load_resource_id, Model_current))
    {
        return;
    }

    Tape_player_play(true);
    Main_set_paused(false);
}

// The snapshots are of the original ROMs, running, so a model with other ROMs only starts, with the tape inserted
static void start_without_auto_load(void)
{
    if (auto_load_model == Model_current_choice() || UI_action_change_model(auto_load_model))
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_TAPE_ONLY_INSERTED);
    }
}

// The conversion of a .wav takes a moment, so the Spectrum waits for it in LOAD "", as only the tape tells if it starts with a program.
// When there is something to ask or no snapshot, it isn't loaded before
static void load_snapshot_before_wav(void)
{
    const int choice = UI_window_open_file_selected_model;

    if (Rzx_recording || !Model_choice_has_original_roms(choice))
    {
        return;
    }

    const int resource_id = get_auto_load_resource(choice, false);
    if (resource_id == 0 || !Model_set_choice(choice) || !Snapshot_z80_apply_resource(resource_id, Model_current))
    {
        return;
    }

    Tape_eject(); // Or it would load the previous tape
    Tape_saver_set_file("", false);
    fill_table();
    Main_set_paused(false);
    waiting_for_wav = true;
}

static void auto_load(bool was_waiting)
{
    const Tape_Block* block = NULL;

    for (int i = 0; i < Tape_block_count && block == NULL; i++)
    {
        if (Tape_block_loads_bytes(&Tape_blocks[i]))
        {
            block = &Tape_blocks[i];
        }
    }

    // LOAD needs a header first, and a tape with only texts has nothing to load
    if (block == NULL || !Tape_block_is_rom_loader_header(block))
    {
        if (was_waiting)
        {
            Tape_player_play(true);
        }
        return;
    }

    auto_load_model = UI_window_open_file_selected_model;
    const char* recording_end_reason = UI_action_choice_recording_end_reason(auto_load_model);

    if (!Model_choice_has_original_roms(auto_load_model))
    {
        UI_action_ask_recording("Load tape", recording_end_reason, start_without_auto_load);
        return;
    }

    const bool code = block->data[1] == ROM_HEADER_TYPE_BYTES;
    if (was_waiting && !code && auto_load_model == Model_current_choice() && Spectrum_is_loading_with_rom())
    {
        Tape_player_play(true);
        Main_set_paused(false);
        return;
    }

    auto_load_resource_id = get_auto_load_resource(auto_load_model, code);
    if (auto_load_resource_id == 0)
    {
        return;
    }

    UI_action_ask_recording("Load tape", recording_end_reason, apply_auto_load);
}

// Returned strings are literals: the notification window keeps the pointer, not a copy
static const char* tape_result_message(Tape_LoadResult result)
{
    switch (result)
    {
        case TAPE_LOAD_ERR_OPEN:       return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "The file could not be opened.";
        case TAPE_LOAD_ERR_READ:       return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "The file could not be read.";
        case TAPE_LOAD_ERR_NO_MEMORY:  return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "Not enough memory.";
        case TAPE_LOAD_ERR_TOO_BIG:    return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "The file is too big.";
        case TAPE_LOAD_ERR_EMPTY:      return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "The file is empty.";
        case TAPE_LOAD_ERR_BAD_HEADER: return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "The header is not valid.";
        case TAPE_LOAD_ERR_TRUNCATED:  return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "The file is truncated or corrupted.";
        case TAPE_LOAD_ERR_WAV_FORMAT: return MESSAGE_TAPE_NOT_LOADED UI_TEXT_DETAIL "Only .wav files with 8 or 16 bits are supported.";
        default:                       return MESSAGE_TAPE_NOT_LOADED;
    }
}

static void tape_done(void* data, bool completed)
{
    TapeJob* job = data;

    if (job->is_wav)
    {
        converting_count--;
    }

    // With another one waiting, the last one is the one that loads
    const bool last = converting_count == 0;
    const bool was_waiting = waiting_for_wav;
    waiting_for_wav = was_waiting && !last;

    if (completed && job->image != NULL)
    {
        Tape_insert(job->image);
        Tape_saver_set_file("", false); // It asks again before changing a tape
        fill_table();

        if (job->is_wav && last)
        {
            UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_TAPE_CONVERTED);
        }

        if (Settings_current.devices.auto_load_media && last)
        {
            auto_load(was_waiting);
        }
    }
    else
    {
        Tape_free_image(job->image);

        if (completed)
        {
            UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, tape_result_message(job->result));
        }
    }

    free(job->file_name);
    free(job);
}

static void render(UI_Window* window)
{
    if (table.row_clicked_count)
    {
        table.row_clicked_count = 0;
        Tape_player_set_index(table.selected_row_id);
        shown_block_index = get_playing_block_index();
        Tape_player_stop();
    }

    select_playing_row();

    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    const float left_x = x;
    float top_y = y;

    const char* name = Tape_file_name != NULL ? Paths_get_file_name(Tape_file_name) : NULL;
    UI_text_render_trim((name == NULL || name[0] == 0) ? "(No tape file)" : name, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR, window->width - 2.0f * UI_theme_current->WINDOW_CLIENT_PADDING);

    // A new tape has no blocks
    const uint16_t can_eject = (!Tape_player_is_playing && Tape_file_name != NULL) ? 0 : UI_BUTTON_DISABLED;
    const uint16_t stopped_with_tape = (!Tape_player_is_playing && Tape_block_count) ? 0 : UI_BUTTON_DISABLED;

    y += UI_text_line_height() + UI_theme_current->CONTROLS_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_FOLDER_OPEN, .flags = UI_SMALL_BUTTON | (Tape_player_is_playing ? UI_BUTTON_DISABLED : 0), .click = button_beta_open_click }, "Open tape file", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_NEW, .flags = UI_SMALL_BUTTON | (Tape_player_is_playing ? UI_BUTTON_DISABLED : 0), .click = UI_action_new_tape }, "New tape file", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_EJECT, .flags = UI_SMALL_BUTTON | can_eject, .click = button_beta_eject_click }, "Eject tape", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_REWIND, .flags = UI_SMALL_BUTTON | stopped_with_tape, .click = button_rewind_click }, "Rewind tape", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_tool_button_render(window, &(UI_Button){ .text = Tape_player_is_playing ? UI_TEXT_ICON_STOP : UI_TEXT_ICON_PLAY, .flags = UI_SMALL_BUTTON | (Tape_block_count ? 0 : UI_BUTTON_DISABLED), .click = button_play_stop_click }, Tape_player_is_playing ? "Stop tape" : "Start tape", &x, &y);

    x += UI_theme_current->TOOL_BUTTON_MARGIN;
    UI_check_render(window, &(UI_Check){ "Auto play", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, (Tape_player_is_playing || Settings_current.devices.tape_instant_loading) ? UI_CHECK_DISABLED : 0, Settings_current.devices.tape_auto_start_stop, auto_start_stop_click }, &x, &y);

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->WINDOW_CLIENT_PADDING;
    speed_list.width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    if (Tape_player_is_playing)
    {
        speed_list.flags |= UI_LIST_DISABLED;
    }
    else
    {
        speed_list.flags &= (~UI_LIST_DISABLED);
    }
    UI_list_render(window, &speed_list, &x, &y);

    x = left_x;
    y += UI_theme_current->CONTROLS_MARGIN;
    if (UI_check_render(window, &(UI_Check){ "Mute while loading fast", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, speed_list.selected_index == SPEED_NORMAL ? UI_CHECK_DISABLED : 0, Settings_current.devices.tape_fast_loading_mute, fast_loading_mute_click }, &x, &y))
    {
        UI_set_tooltip("Without the sound the tape loads faster");
    }

    x = left_x;
    y += UI_theme_current->TOOL_BUTTON_SIZE;
    y += UI_theme_current->WINDOW_CLIENT_PADDING;

    if (archive_text_count)
    {
        archive_info.width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
        archive_info.content_height = (float)archive_line_count * UI_text_line_height();
        UI_collapsible_render(window, &archive_info, &x, &y);

        x = left_x;
        y += UI_theme_current->WINDOW_CLIENT_PADDING;
    }

    table.width = window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    table.height = window->height - y + top_y - UI_theme_current->WINDOW_TITLE_BAR_HEIGHT - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f - UI_theme_current->TOOL_BUTTON_SIZE - UI_theme_current->CONTROLS_MARGIN;
    // A long archive info doesn't leave the table without rows
    if (table.height < UI_theme_current->LIST_ROW_HEIGHT * 2.0f)
    {
        table.height = UI_theme_current->LIST_ROW_HEIGHT * 2.0f;
    }

    top_y = y;
    UI_table_render(window, &table, &x, &y);

    x = left_x;
    y = top_y + table.height + UI_theme_current->CONTROLS_MARGIN;
    UI_check_render(window, &(UI_Check){ "Expand blocks", 0.0f, UI_theme_current->TOOL_BUTTON_SIZE, 0, Settings_current.devices.tape_expand_blocks, expand_blocks_click }, &x, &y);
}

static void on_close(void)
{
    UI_window_save_layout(&UI_window_tape_manager, &Settings_current.windows.tape_manager);
}

UI_Window UI_window_tape_manager =
{
    "Tape manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    272.0f, 480.0f, 400.0f, 1060.0f
};

void UI_window_tape_manager_open(void)
{
    if (!UI_window_restore_layout(&UI_window_tape_manager, &Settings_current.windows.tape_manager))
    {
        UI_window_tape_manager.x = 10.0f;
        UI_window_tape_manager.y = 10.0f;
        UI_window_tape_manager.width = 360.0f;
        UI_window_tape_manager.height = max(UI_viewport_height * 0.8f, UI_window_tape_manager.min_height);
    }

    if (Settings_current.devices.tape_instant_loading)
    {
        speed_list.selected_index = SPEED_FASTEST;
    }
    else if (Settings_current.devices.tape_fast_loading)
    {
        speed_list.selected_index = SPEED_FAST;
    }
    else
    {
        speed_list.selected_index = SPEED_NORMAL;
    }

    speed_list.click = speed_list_click;
    archive_info.expanded = Settings_current.devices.tape_archive_info_expanded;

    UI_window_open(&UI_window_tape_manager);
}

void UI_window_tape_manager_clean_up(void)
{
    UI_table_clean_up(&table);
}

void UI_window_tape_manager_open_file(const char* file_name)
{
    if (file_name == NULL || (!Paths_has_file_extension(file_name, "tzx") && !Paths_has_file_extension(file_name, "tap") && !Paths_has_file_extension(file_name, "wav")))
    {
        return;
    }

    TapeJob* job = calloc(1, sizeof(TapeJob));
    if (job == NULL)
    {
        return;
    }

    job->file_name = string_copy(file_name);
    if (job->file_name == NULL)
    {
        free(job);
        return;
    }

    job->is_wav = Paths_has_file_extension(file_name, "wav");
    if (job->is_wav)
    {
        converting_count++;
        if (Settings_current.devices.auto_load_media)
        {
            load_snapshot_before_wav();
        }
    }

    Jobs_run(tape_work, tape_done, job);
}

bool UI_window_tape_manager_insert_saved(const char* file_name, int block_index)
{
    Tape_LoadResult result;
    Tape_Image* image = Tape_read_file(file_name, &result);
    if (image == NULL)
    {
        return false;
    }

    Tape_insert(image);
    Tape_player_set_index(block_index);
    fill_table();
    return true;
}

bool UI_window_tape_manager_is_converting(void)
{
    return converting_count > 0;
}

bool UI_window_tape_manager_is_waiting(void)
{
    return waiting_for_wav && Spectrum_is_loading_with_rom();
}

void UI_window_tape_manager_get_block_status(int* index, int* count, const char** description)
{
    *description = "\0";
    *count = table.row_count;
    *index = 0;

    // The table can be empty: the blocks of a loop are only listed when they are expanded
    if (Tape_player_block_count == 0 || table.row_count == 0)
    {
        return;
    }

    if (Tape_player_block_index >= Tape_player_block_count)
    {
        *index = table.row_count;
        *description = table.rows[table.row_count - 1].column_values[COLUMN_DESCRIPTION];
    }
    else
    {
        const int row = find_block_row(Tape_player_blocks[Tape_player_block_index].block_index);
        if (row >= 0)
        {
            *index = row + 1;
            *description = table.rows[row].column_values[COLUMN_DESCRIPTION];
        }
    }

    while (*description[0] == ' ')
    {
        (*description)++;
    }
}
