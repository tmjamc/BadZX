#include "ui_window_memory_search.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "compiler.h"
#include "main.h"
#include "memory_search.h"
#include "models.h"
#include "rzx.h"
#include "settings.h"
#include "ui_actions.h"
#include "ui_button.h"
#include "ui_debugger_memory.h"
#include "ui_dropdown.h"
#include "ui_edit.h"
#include "ui_main.h"
#include "ui_rect.h"
#include "ui_scrollbar.h"
#include "ui_text.h"
#include "ui_theme.h"
#include "ui_window_debugger.h"
#include "ui_window_error.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define CHARACTER_WIDTH   8.0f
#define ROW_HEIGHT        18.0f
#define CONTROL_HEIGHT    28.0f
#define TEXT_HEIGHT       24.0f
#define BOX_PADDING       8.0f
#define SCROLLBAR_SPACE   10.0f

#define KIND_WIDTH        128.0f
#define EDIT_WIDTH        64.0f
#define SEARCH_WIDTH      72.0f
#define NEW_WIDTH         60.0f
#define CLIENT_WIDTH      (KIND_WIDTH + EDIT_WIDTH + SEARCH_WIDTH + NEW_WIDTH + 24.0f)

#define ADDRESS_CHARACTERS 7 // The page and the address, with paging
#define NOW_COLUMN        88.0f
#define BEFORE_COLUMN     152.0f

// The values are in rows with a text box while one is edited
#define VALUE_ROW_HEIGHT  26.0f
#define VALUE_ROWS        5
#define FREEZE_COLUMN     0.0f
#define VALUE_ADDRESS     28.0f
#define VALUE_NOW         92.0f
#define VALUE_VALUE       130.0f
#define VALUE_NAME        178.0f
#define REMOVE_WIDTH      20.0f
#define VALUE_WIDTH       44.0f

#define RESULTS_MIN_ROWS  5
#define RESULTS_ROWS      10
#define HEADER_HEIGHT     22.0f
#define VALUES_BOX_HEIGHT (BOX_PADDING * 2.0f + HEADER_HEIGHT + VALUE_ROWS * VALUE_ROW_HEIGHT)

// The theme: title bar and margins
#define FRAME_HEIGHT      (29.0f + 16.0f + CONTROL_HEIGHT + 4.0f + TEXT_HEIGHT + 4.0f + 8.0f + TEXT_HEIGHT + 4.0f + VALUES_BOX_HEIGHT + 16.0f)
#define RESULTS_HEIGHT(rows) (BOX_PADDING * 2.0f + HEADER_HEIGHT + (float)(rows) * ROW_HEIGHT)
#define WINDOW_WIDTH      (16.0f + CLIENT_WIDTH + 16.0f)
#define WINDOW_MIN_HEIGHT (FRAME_HEIGHT + RESULTS_HEIGHT(RESULTS_MIN_ROWS))
#define WINDOW_HEIGHT     (FRAME_HEIGHT + RESULTS_HEIGHT(RESULTS_ROWS))
#define WINDOW_MAX_HEIGHT 2000.0f

#define NO_VALUE          -1
#define VALUE_TEXT_LENGTH 3

static void search(void);
static void accept_value(void);
static void stop_editing(void);

static Memory_SearchKind kind = MEMORY_SEARCH_EQUAL;
static char search_text[VALUE_TEXT_LENGTH + 1] = "";
static UI_Edit search_edit = { search_text, EDIT_WIDTH, CONTROL_HEIGHT, .max_length = VALUE_TEXT_LENGTH, .on_accept = search };

static UI_Scrollbar results_scrollbar = { .orientation = 1 };
static UI_Scrollbar values_scrollbar = { .orientation = 1 };
static int hover_result = 0;
static int hover_value = 0;

static char value_text[VALUE_TEXT_LENGTH + 1] = "";
static UI_Edit value_edit = { value_text, VALUE_WIDTH, TEXT_HEIGHT, .max_length = VALUE_TEXT_LENGTH, .on_accept = accept_value };
static UI_Edit name_edit = { NULL, 0.0f, TEXT_HEIGHT, .max_length = MEMORY_SEARCH_NAME_SIZE - 1, .on_accept = stop_editing };
static int edited_value = 0;

// A number from 0 to 255, or in hexadecimal with a $. Returns NO_VALUE if it isn't
static int read_value(const char* text)
{
    const bool is_hex = text[0] == '$';
    const char* digits = is_hex ? text + 1 : text;
    const size_t length = strlen(digits);
    if (length == 0 || strspn(digits, is_hex ? "0123456789abcdefABCDEF" : "0123456789") != length)
    {
        return NO_VALUE;
    }

    const long value = strtol(digits, NULL, is_hex ? 16 : 10);
    return value <= 0xff ? (int)value : NO_VALUE;
}

// The change wouldn't be in a recording, and the rewind is only showing a moment
static bool can_write(void)
{
    return !Rzx_playing && !Rzx_recording && !Main_rewinding && !Main_rzx_seeking;
}

static void stop_editing(void)
{
    if (UI_active_editor == &search_edit || UI_active_editor == &value_edit || UI_active_editor == &name_edit)
    {
        UI_active_editor = NULL;
    }
}

#pragma region Search
// The first search has nothing to compare with
static int get_kind_count(void)
{
    return Memory_search_started ? 5 : 2;
}

static Memory_SearchKind get_kind(int index)
{
    static const Memory_SearchKind NEXT[] = { MEMORY_SEARCH_EQUAL, MEMORY_SEARCH_CHANGED, MEMORY_SEARCH_UNCHANGED, MEMORY_SEARCH_HIGHER, MEMORY_SEARCH_LOWER };
    return Memory_search_started ? NEXT[index] : index == 0 ? MEMORY_SEARCH_EQUAL : MEMORY_SEARCH_ANY;
}

// Another model can have forgotten the search
static int get_kind_index(void)
{
    for (int i = 0; i < get_kind_count(); i++)
    {
        if (get_kind(i) == kind)
        {
            return i;
        }
    }

    kind = MEMORY_SEARCH_EQUAL;
    return 0;
}

static const char* get_kind_name(int index)
{
    static const char* const NAMES[] = { "Equal to", "Any value", "Changed", "Not changed", "Higher", "Lower" };
    return NAMES[get_kind(index)];
}

static void select_kind(int index)
{
    kind = get_kind(index);
}

static bool can_search(void)
{
    return (kind != MEMORY_SEARCH_EQUAL || read_value(search_text) != NO_VALUE) && (!Memory_search_started || Memory_search_count > 0);
}

static void search(void)
{
    if (!can_search())
    {
        UI_edit_select_all(&search_edit);
        return;
    }

    if (!Memory_search_run(kind, (uint8_t)max(read_value(search_text), 0)))
    {
        UI_window_error_show("Not enough memory for the search.");
        return;
    }

    if (kind == MEMORY_SEARCH_ANY)
    {
        kind = MEMORY_SEARCH_CHANGED;
    }
    results_scrollbar.thumb_position = 0.0f;
    results_scrollbar.client_position = 0.0f;
    search_text[0] = '\0'; // The next one will be another
    stop_editing(); // The keys go back to the game
}

static void new_search(void)
{
    Memory_search_restart();
    kind = MEMORY_SEARCH_EQUAL;
    search_text[0] = '\0';
}

static void render_search(const UI_Window* window, float x, float y)
{
    const int index = get_kind_index();
    if (UI_dropdown_render(window, &(UI_Dropdown){ KIND_WIDTH, 0, get_kind_count(), index, get_kind_name, select_kind }, &x, &y))
    {
        UI_set_tooltip(Memory_search_started ? "What to keep, compared with the last search" : "What to look for");
    }

    x += UI_theme_current->CONTROLS_MARGIN;
    search_edit.flags = kind == MEMORY_SEARCH_EQUAL ? 0 : UI_EDIT_DISABLED;
    if (UI_edit_render(window, &search_edit, &x, &y) && kind == MEMORY_SEARCH_EQUAL)
    {
        UI_set_tooltip("From 0 to 255, or in hexadecimal with $");
    }

    x += EDIT_WIDTH + UI_theme_current->CONTROLS_MARGIN;
    UI_button_row_render(window, (UI_Button[])
    {
        { .text = "Search", .width = SEARCH_WIDTH, .flags = can_search() ? 0 : UI_BUTTON_DISABLED, .click = search },
        { .text = "New", .width = NEW_WIDTH, .flags = Memory_search_started ? 0 : UI_BUTTON_DISABLED, .click = new_search }
    }, 2, x, y);
}

static void get_status(char* text, size_t size)
{
    if (!Memory_search_started)
    {
        snprintf(text, size, "Search for the lives that you have now.");
    }
    else if (Memory_search_count == 0)
    {
        snprintf(text, size, "Not found. Choose New to start again.");
    }
    else if (Memory_search_count == 1)
    {
        snprintf(text, size, "1 address. Click it to change its value.");
    }
    else
    {
        snprintf(text, size, "%d addresses. Play, and search again.", Memory_search_count);
    }
}
#pragma endregion

#pragma region Results
// With its page, in the models that have several in the same address
static void get_address_text(Memory_SearchPlace place, char* text, size_t size)
{
    const uint16_t address = Memory_search_get_address(place);
    if (Model_current->paging_enabled)
    {
        snprintf(text, size, "%d:%04X", place.page, address);
    }
    else
    {
        snprintf(text, size, "%04X", address);
    }
}

static void add_result(void)
{
    if (hover_result >= Memory_search_count)
    {
        return;
    }

    const int index = Memory_search_add_value(Memory_search_get_place(hover_result));
    if (index == -1)
    {
        UI_window_error_show("There are too many values. Remove one first.");
        return;
    }

    // Drawn in the next frame, at the end
    values_scrollbar.thumb_position = index >= VALUE_ROWS ? values_scrollbar.track_size : 0.0f;
}

static void results_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;
    UI_scrollbar_scroll(&results_scrollbar, delta_y);
}

static void values_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;
    UI_scrollbar_scroll(&values_scrollbar, delta_y);
}

// Returns the first visible row
static int render_scrollbar(const UI_Window* window, UI_Scrollbar* scrollbar, float x, float y, int rows, int count, float row_height)
{
    scrollbar->x = x;
    scrollbar->y = y;
    scrollbar->parent_size = (float)rows * row_height;
    scrollbar->client_size = (float)count * row_height;
    UI_scrollbar_render(window, scrollbar);
    return count > rows ? max(0, min(count - rows, (int)roundf(scrollbar->client_position / row_height))) : 0;
}

static void render_results(const UI_Window* window, float x, float y, float width, int rows)
{
    const float* dim_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
    UI_text_render("Address", x, y, dim_color);
    UI_text_render("Now", x + NOW_COLUMN, y, dim_color);
    UI_text_render("Last search", x + BEFORE_COLUMN, y, dim_color);
    y += HEADER_HEIGHT;

    const float row_width = width - SCROLLBAR_SPACE;
    const int first = render_scrollbar(window, &results_scrollbar, x + row_width + 2.0f, y, rows, Memory_search_count, ROW_HEIGHT);
    for (int row = 0; row < rows && first + row < Memory_search_count; row++)
    {
        const Memory_SearchPlace place = Memory_search_get_place(first + row);
        const uint8_t now = Memory_search_read(place);
        const uint8_t before = Memory_search_get_previous(place);
        const float row_y = y + (float)row * ROW_HEIGHT;
        const bool hover = UI_is_mouse_over(window, x, row_y, row_width, ROW_HEIGHT - 1.0f) && UI_dragging_scrollbar == NULL;
        if (hover)
        {
            UI_rect_fill(x - 2.0f, row_y, row_width, ROW_HEIGHT, 0.0f, UI_theme_current->LIST_ROW_HOVER_BACKGROUND_COLOR);
            hover_result = first + row;
            UI_set_hover_action(add_result);
            UI_set_tooltip("Add it to your values");
        }

        char text[16];
        get_address_text(place, text, sizeof(text));
        UI_text_render_mono(text, x, row_y, hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR);
        snprintf(text, sizeof(text), "%3d", now);
        UI_text_render_mono(text, x + NOW_COLUMN, row_y, now != before ? UI_theme_current->LIST_SELECTED_MARK_COLOR : UI_theme_current->CONTROLS_HOVER_TEXT_COLOR);
        snprintf(text, sizeof(text), "%3d", before);
        UI_text_render_mono(text, x + BEFORE_COLUMN, row_y, dim_color);
    }

    if (UI_is_mouse_over(window, x, y, width, (float)rows * ROW_HEIGHT))
    {
        UI_set_hover_wheel(NULL, results_wheel);
    }
}
#pragma endregion

#pragma region Values
static void freeze_click(void)
{
    Memory_search_set_frozen(hover_value, !Memory_search_values[hover_value].frozen);
}

static void show_in_debugger(void)
{
    const Memory_SearchPlace place = Memory_search_values[hover_value].place;
    UI_debugger_memory_show_ram(place.page, place.offset, Memory_search_get_address(place));
}

static void edit_value_click(void)
{
    edited_value = hover_value;
    snprintf(value_text, sizeof(value_text), "%d", Memory_search_values[hover_value].value);
    value_edit.has_undo = false;
    UI_active_editor = &value_edit;
    UI_edit_select_all(&value_edit);
}

static void accept_value(void)
{
    const int value = read_value(value_text);
    if (value == NO_VALUE)
    {
        UI_edit_select_all(&value_edit);
        return;
    }

    if (can_write())
    {
        Memory_search_write_value(edited_value, (uint8_t)value);
    }
    stop_editing();
}

// Its text is the name itself
static void edit_name_click(void)
{
    edited_value = hover_value;
    name_edit.text = Memory_search_values[hover_value].name;
    name_edit.has_undo = false;
    UI_active_editor = &name_edit;
    UI_edit_select_all(&name_edit);
}

static void remove_click(void)
{
    stop_editing();
    Memory_search_remove_value(hover_value);
}

// Returns true if the mouse is over a part of a row, which is lightened
static bool render_cell(const UI_Window* window, float x, float y, float width, void(*click)(void), const char* tooltip)
{
    if (UI_dragging_scrollbar != NULL || !UI_is_mouse_over(window, x, y, width - 1.0f, VALUE_ROW_HEIGHT - 1.0f))
    {
        return false;
    }

    UI_rect_fill(x, y + 1.0f, width, TEXT_HEIGHT, 2.0f, UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR);
    UI_set_hover_action(click);
    UI_set_tooltip(tooltip);
    return true;
}

static void render_value(const UI_Window* window, int index, float x, float y, float width)
{
    const Memory_SearchValue* v = &Memory_search_values[index];
    const float* text_color = UI_theme_current->CONTROLS_TEXT_COLOR;
    const float* light_color = UI_theme_current->CONTROLS_HOVER_TEXT_COLOR;
    const float* dim_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
    const float mono_y = y + 3.0f;
    const float remove_x = x + width - REMOVE_WIDTH;
    char text[16];

    if (UI_is_mouse_over(window, x, y, width, VALUE_ROW_HEIGHT - 1.0f))
    {
        hover_value = index;
    }

    const float box_size = 20.0f;
    const bool freeze_hover = can_write() && render_cell(window, x + FREEZE_COLUMN, y, TEXT_HEIGHT, freeze_click, v->frozen ? "Let it change" : "Freeze it: the game can't change it");
    UI_rect_fill(x + FREEZE_COLUMN + 2.0f, y + 3.0f, box_size, box_size, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->CONTROLS_BACKGROUND_COLOR);
    if (v->frozen)
    {
        UI_text_render(UI_TEXT_ICON_CHECKMARK, x + FREEZE_COLUMN + 4.0f, y + 1.0f, freeze_hover ? light_color : text_color);
    }

    const bool in_debugger = UI_window_find_index(&UI_window_debugger) != -1;
    const float address_width = ADDRESS_CHARACTERS * CHARACTER_WIDTH;
    const bool address_hover = in_debugger && render_cell(window, x + VALUE_ADDRESS - 4.0f, y, address_width, show_in_debugger, "Show it in the debugger");
    get_address_text(v->place, text, sizeof(text));
    UI_text_render_mono(text, x + VALUE_ADDRESS, mono_y, address_hover ? light_color : text_color);

    snprintf(text, sizeof(text), "%3d", Memory_search_read(v->place));
    UI_text_render_mono(text, x + VALUE_NOW, mono_y, dim_color);

    float edit_x = x + VALUE_VALUE;
    float edit_y = y + 1.0f;
    if (UI_active_editor == &value_edit && edited_value == index)
    {
        UI_edit_render(window, &value_edit, &edit_x, &edit_y);
    }
    else
    {
        if (can_write())
        {
            (void)render_cell(window, edit_x, y, VALUE_WIDTH, edit_value_click, "Change it");
        }
        snprintf(text, sizeof(text), "%3d", v->value);
        UI_text_render_mono(text, edit_x + 8.0f, mono_y, light_color);
    }

    edit_x = x + VALUE_NAME;
    edit_y = y + 1.0f;
    name_edit.width = remove_x - 4.0f - edit_x;
    if (UI_active_editor == &name_edit && edited_value == index)
    {
        UI_edit_render(window, &name_edit, &edit_x, &edit_y);
    }
    else
    {
        (void)render_cell(window, edit_x, y, name_edit.width, edit_name_click, "Its name in the .pok file");
        UI_text_render_trim(v->name[0] ? v->name : "Name", edit_x + 6.0f, y + 1.0f, v->name[0] ? text_color : dim_color, name_edit.width - 12.0f);
    }

    const bool remove_hover = render_cell(window, remove_x, y, REMOVE_WIDTH, remove_click, "Remove");
    UI_text_render(UI_TEXT_ICON_CROSS, remove_x + 1.0f, y + 1.0f, remove_hover ? light_color : dim_color);
}

static void render_values(const UI_Window* window, float x, float y, float width)
{
    const float* dim_color = UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
    if (Memory_search_value_count == 0)
    {
        UI_text_render("(No values: click an address to add it)", x, y, dim_color);
        return;
    }

    UI_text_render("Freeze", x, y, dim_color);
    UI_text_render("Now", x + VALUE_NOW, y, dim_color);
    UI_text_render("Value", x + VALUE_VALUE + 6.0f, y, dim_color);
    UI_text_render("Name", x + VALUE_NAME + 6.0f, y, dim_color);
    y += HEADER_HEIGHT;

    const float row_width = width - SCROLLBAR_SPACE;
    const int first = render_scrollbar(window, &values_scrollbar, x + row_width + 2.0f, y, VALUE_ROWS, Memory_search_value_count, VALUE_ROW_HEIGHT);
    if ((UI_active_editor == &value_edit || UI_active_editor == &name_edit) && (edited_value < first || edited_value >= min(first + VALUE_ROWS, Memory_search_value_count)))
    {
        stop_editing();
    }

    for (int row = 0; row < VALUE_ROWS && first + row < Memory_search_value_count; row++)
    {
        render_value(window, first + row, x, y + (float)row * VALUE_ROW_HEIGHT, row_width);
    }

    if (UI_is_mouse_over(window, x, y, width, VALUE_ROWS * VALUE_ROW_HEIGHT))
    {
        UI_set_hover_wheel(NULL, values_wheel);
    }
}
#pragma endregion

static void render_box(float x, float y, float width, float height)
{
    UI_rect_render(x, y, width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
}

static void render(UI_Window* window)
{
    // Another model can have forgotten the values, and a recording doesn't let them change
    if ((UI_active_editor == &value_edit && !can_write()) || (Memory_search_value_count == 0 && UI_active_editor != &search_edit))
    {
        stop_editing();
    }

    if (!UI_window_render(window))
    {
        return;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float x = window->x + padding;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding;
    const float inner_width = CLIENT_WIDTH - BOX_PADDING * 2.0f;

    render_search(window, x, y);
    y += CONTROL_HEIGHT + 4.0f;

    char status[64];
    get_status(status, sizeof(status));
    UI_text_render(status, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    y += TEXT_HEIGHT + 4.0f;

    const float results_height = RESULTS_HEIGHT(RESULTS_MIN_ROWS) + window->height - WINDOW_MIN_HEIGHT;
    render_box(x, y, CLIENT_WIDTH, results_height);
    render_results(window, x + BOX_PADDING, y + BOX_PADDING, inner_width, (int)((results_height - RESULTS_HEIGHT(0)) / ROW_HEIGHT));
    y += results_height + 8.0f;

    const char* title = Rzx_playing || Rzx_recording ? "Your values: read only in a recording" : "Your values";
    UI_text_render(title, x, y, UI_theme_current->CONTROLS_TEXT_COLOR);
    float button_x = x + CLIENT_WIDTH - UI_theme_current->TOOL_BUTTON_SIZE;
    const uint16_t flags = (uint16_t)(UI_SMALL_BUTTON | (Memory_search_value_count > 0 ? 0 : UI_BUTTON_DISABLED));
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_SAVE, .flags = flags, .click = UI_action_save_pokes }, "Save your values as a .pok file", &button_x, &y);
    y += TEXT_HEIGHT + 4.0f;

    render_box(x, y, CLIENT_WIDTH, VALUES_BOX_HEIGHT);
    render_values(window, x + BOX_PADDING, y + BOX_PADDING, inner_width);
}

// The search and the values stay, also the frozen ones
static void on_close(void)
{
    stop_editing();
    UI_window_save_layout(&UI_window_memory_search, &Settings_current.windows.memory_search);
}

UI_Window UI_window_memory_search =
{
    "Memory search", 0.0f, 0.0f, WINDOW_WIDTH, WINDOW_HEIGHT,
    0,
    render, on_close,
    WINDOW_WIDTH, WINDOW_MIN_HEIGHT, WINDOW_WIDTH, WINDOW_MAX_HEIGHT
};

void UI_window_memory_search_open(void)
{
    if (!UI_window_restore_layout(&UI_window_memory_search, &Settings_current.windows.memory_search))
    {
        UI_window_memory_search.height = max(WINDOW_MIN_HEIGHT, min(WINDOW_HEIGHT, UI_viewport_height));
        UI_window_memory_search.x = 10.0f;
        UI_window_memory_search.y = 10.0f;
    }

    UI_window_open(&UI_window_memory_search);
}
