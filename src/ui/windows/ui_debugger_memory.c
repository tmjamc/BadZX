#include "ui_debugger_memory.h"

#include <stdio.h>
#include <math.h>
#include "compiler.h"
#include "main.h"
#include "keyboard.h"
#include "memory.h"
#include "models.h"
#include "rzx.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_dropdown.h"
#include "ui_edit.h"
#include "ui_hex_edit.h"
#include "ui_rect.h"
#include "ui_scrollbar.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define CHARACTER_WIDTH     8.0f
#define ROW_HEIGHT          18.0f
#define HEADER_HEIGHT       28.0f
#define HEADER_MARGIN       4.0f

#define ROW_BYTES           16
#define VISIBLE_BYTES       (UI_DEBUGGER_MEMORY_ROWS * ROW_BYTES)
#define BYTES_COLUMN        6 // After the address
#define BYTE_CHARACTERS     3
#define TEXT_COLUMN         (BYTES_COLUMN + ROW_BYTES * BYTE_CHARACTERS + 1)
#define ROW_CHARACTERS      (TEXT_COLUMN + ROW_BYTES)

#define PAGE_SIZE           0x4000
#define MAP_SIZE            0x10000
#define INVES_UNDER_ROM     3

#define VIEW_WIDTH          152.0f
#define ADDRESS_WIDTH       64.0f
#define ADDRESS_TEXT_LENGTH 5 // $ and four digits
#define VIEWS_MAX           24
#define WHEEL_LINE          40 // Three rows in each step of the wheel
#define NO_ADDRESS          -1

// MEMORY_PAGE_NONE is the map of the CPU, and the other ones a page, with its addresses from 0
static Memory_Page views[VIEWS_MAX];
static int view_count = 0;
static Memory_Page view = { MEMORY_PAGE_NONE, 0 };

static int top_address = 0;
static int shown_address = NO_ADDRESS; // The one that was looked for
static int hover_address = NO_ADDRESS;
static UI_Scrollbar scrollbar = { .orientation = 1 };

static void go_to_address(void);

static char address_text[ADDRESS_TEXT_LENGTH + 1] = "";
static UI_Edit address_edit = { address_text, ADDRESS_WIDTH, HEADER_HEIGHT, .max_length = ADDRESS_TEXT_LENGTH, .on_accept = go_to_address };

#pragma region Views
static void add_view(Memory_PageType type, int number)
{
    if (view_count < VIEWS_MAX)
    {
        views[view_count++] = (Memory_Page){ type, number };
    }
}

// Without paging the CPU sees all the memory, but what is under the ROM of the Inves and the ROM of the Beta disk
static void update_views(void)
{
    view_count = 0;
    add_view(MEMORY_PAGE_NONE, 0);

    if (Model_current->paging_enabled)
    {
        for (int i = 0; i < Model_current->ram_pages_count; i++)
        {
            add_view(MEMORY_PAGE_RAM, i);
        }
        for (int i = 0; i < Model_current->rom_pages_count; i++)
        {
            add_view(MEMORY_PAGE_ROM, i);
        }
    }
    else if (Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID)
    {
        add_view(MEMORY_PAGE_RAM, INVES_UNDER_ROM);
    }

    if (Memory_get_beta_disk_rom() != NULL)
    {
        add_view(MEMORY_PAGE_BETA_DISK, 0);
    }
}

// The model can have changed: then it goes back to the map
static int get_view_index(void)
{
    for (int i = 0; i < view_count; i++)
    {
        if (views[i].type == view.type && views[i].number == view.number)
        {
            return i;
        }
    }

    view = views[0];
    return 0;
}

static const char* get_view_name(int index)
{
    static char name[24];

    switch (views[index].type)
    {
        case MEMORY_PAGE_RAM:       snprintf(name, sizeof(name), Model_current->paging_enabled ? "RAM %d" : "RAM under ROM", views[index].number); break;
        case MEMORY_PAGE_ROM:       snprintf(name, sizeof(name), "ROM %d", views[index].number); break;
        case MEMORY_PAGE_BETA_DISK: snprintf(name, sizeof(name), "TR-DOS"); break;
        default:                    snprintf(name, sizeof(name), "All addresses"); break;
    }

    return name;
}

static int get_view_size(void)
{
    return view.type == MEMORY_PAGE_NONE ? MAP_SIZE : PAGE_SIZE;
}

static uint8_t read_byte(int address)
{
    switch (view.type)
    {
        case MEMORY_PAGE_RAM:       return Memory_get_ram_page(view.number)[address];
        case MEMORY_PAGE_ROM:       return Memory_get_rom_page(view.number)[address];
        case MEMORY_PAGE_BETA_DISK: return Memory_get_beta_disk_rom()[address];
        default:                    return Memory_read((uint16_t)address);
    }
}

static bool is_writable(int address)
{
    return UI_debugger_can_edit() && (view.type == MEMORY_PAGE_RAM || (view.type == MEMORY_PAGE_NONE && Memory_is_ram((uint16_t)address)));
}
#pragma endregion

#pragma region Actions
bool UI_debugger_can_edit(void)
{
    return Main_paused && !Main_rewinding && !Main_rzx_seeking && !Rzx_playing && !Rzx_recording;
}

static void set_top_address(int address)
{
    top_address = max(0, min(get_view_size() - VISIBLE_BYTES, address & ~(ROW_BYTES - 1)));
}

static void show_address(int address)
{
    UI_hex_edit_stop();
    shown_address = address & (get_view_size() - 1);
    set_top_address(shown_address);
}

void UI_debugger_memory_show(uint16_t address)
{
    view = (Memory_Page){ MEMORY_PAGE_NONE, 0 };
    show_address(address);
}

void UI_debugger_memory_show_ram(int page, uint16_t offset, uint16_t address)
{
    if (!Model_current->paging_enabled)
    {
        UI_debugger_memory_show(address);
        return;
    }

    view = (Memory_Page){ MEMORY_PAGE_RAM, page };
    show_address(offset);
}

static void select_view(int index)
{
    view = views[index];
    shown_address = NO_ADDRESS;
    UI_hex_edit_stop();
    set_top_address(0);
}

static void go_to_address(void)
{
    const int address = UI_hex_read(address_text);
    if (address != UI_HEX_NO_VALUE)
    {
        show_address(address);
    }
    UI_edit_select_all(&address_edit);
}

static void edit_byte(int address);

static void move_edit(int address, int key)
{
    switch (key)
    {
        case KEYBOARD_KEY_LEFT:      edit_byte(address - 1); break;
        case KEYBOARD_KEY_RIGHT:     edit_byte(address + 1); break;
        case KEYBOARD_KEY_UP:        edit_byte(address - ROW_BYTES); break;
        case KEYBOARD_KEY_DOWN:      edit_byte(address + ROW_BYTES); break;
        case KEYBOARD_KEY_PAGE_UP:   edit_byte(address - VISIBLE_BYTES); break;
        case KEYBOARD_KEY_PAGE_DOWN: edit_byte(address + VISIBLE_BYTES); break;
        default: break;
    }
}

static void write_byte(int address, uint16_t value)
{
    if (!is_writable(address))
    {
        return;
    }

    if (view.type == MEMORY_PAGE_RAM)
    {
        Memory_write_ram_page(view.number, (uint16_t)address, (uint8_t)value);
    }
    else
    {
        Memory_write((uint16_t)address, (uint8_t)value);
    }
    edit_byte(address + 1);
}

// Where it can't be written, it stays as it was
static void edit_byte(int address)
{
    if (address < 0 || address >= get_view_size() || !is_writable(address))
    {
        return;
    }

    if (address < top_address)
    {
        set_top_address(address);
    }
    else if (address >= top_address + VISIBLE_BYTES)
    {
        set_top_address(address - VISIBLE_BYTES + ROW_BYTES);
    }
    UI_hex_edit_start(write_byte, address, 2, move_edit);
}

static void byte_click(void)
{
    edit_byte(hover_address);
}

static void wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    set_top_address(top_address - delta_y / WHEEL_LINE * ROW_BYTES);
}
#pragma endregion

static void render_header(const UI_Window* window, float x, float y, float width)
{
    const float right_x = x + width;
    UI_dropdown_render(window, &(UI_Dropdown){ VIEW_WIDTH, (uint16_t)(view_count > 1 ? 0 : UI_DROPDOWN_DISABLED), view_count, get_view_index(), get_view_name, select_view }, &x, &y);

    x += UI_theme_current->CONTROLS_MARGIN;
    if (UI_edit_render(window, &address_edit, &x, &y))
    {
        UI_set_tooltip("Address, in hexadecimal");
    }
    x += ADDRESS_WIDTH + UI_theme_current->TOOL_BUTTON_MARGIN;

    float button_y = y + (HEADER_HEIGHT - UI_theme_current->TOOL_BUTTON_SIZE) / 2.0f;
    const uint16_t flags = (uint16_t)(UI_SMALL_BUTTON | (UI_hex_read(address_text) != UI_HEX_NO_VALUE ? 0 : UI_BUTTON_DISABLED));
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_SEARCH, .flags = flags, .click = go_to_address }, "Show this address", &x, &button_y);

    if (Rzx_playing || Rzx_recording)
    {
        const char* text = "Read only in a recording";
        UI_text_render(text, right_x - UI_text_width(text), y + 2.0f, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    }
}

static void render_scrollbar(const UI_Window* window, float x, float y)
{
    const int last_top = get_view_size() - VISIBLE_BYTES;
    scrollbar.x = x;
    scrollbar.y = y;
    scrollbar.parent_size = UI_DEBUGGER_MEMORY_ROWS * ROW_HEIGHT;
    scrollbar.client_size = (float)(get_view_size() / ROW_BYTES) * ROW_HEIGHT;
    (void)UI_scrollbar_update(&scrollbar);

    if (UI_dragging_scrollbar == &scrollbar)
    {
        set_top_address((int)roundf(scrollbar.thumb_position / (scrollbar.track_size - scrollbar.thumb_size) * (float)last_top));
    }
    else
    {
        scrollbar.thumb_position = (float)top_address / (float)last_top * (scrollbar.track_size - scrollbar.thumb_size);
    }

    UI_scrollbar_render(window, &scrollbar);
}

static void render_row(int address, float x, float y)
{
    char text[ROW_CHARACTERS + 1];
    snprintf(text, sizeof(text), "%04X", address);
    UI_text_render_mono(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    char characters[ROW_BYTES + 1];
    int length = 0;
    for (int i = 0; i < ROW_BYTES; i++)
    {
        const float byte_x = x + (float)(BYTES_COLUMN + i * BYTE_CHARACTERS) * CHARACTER_WIDTH;
        const uint8_t byte = read_byte(address + i);
        characters[i] = (char)(byte >= ' ' && byte < 0x7f ? byte : '.');

        if (UI_hex_edit_is_active(write_byte, address + i))
        {
            UI_hex_edit_render(byte, byte_x, y);
            length += snprintf(text + length, sizeof(text) - (size_t)length, "   ");
            continue;
        }

        const float* background = address + i == hover_address && is_writable(hover_address) ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR :
                                  address + i == shown_address ? UI_theme_current->TABLE_ROW_SELECTED_BACKGROUND_COLOR : NULL;
        if (background != NULL)
        {
            UI_rect_fill(byte_x - 2.0f, y, 2.0f * CHARACTER_WIDTH + 4.0f, ROW_HEIGHT, 2.0f, background);
        }
        length += snprintf(text + length, sizeof(text) - (size_t)length, "%02X ", byte);
    }
    characters[ROW_BYTES] = 0;

    UI_text_render_mono(text, x + BYTES_COLUMN * CHARACTER_WIDTH, y, Main_paused ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR);
    UI_text_render_mono(characters, x + TEXT_COLUMN * CHARACTER_WIDTH, y, UI_theme_current->CONTROLS_TEXT_COLOR);
}

void UI_debugger_memory_close(void)
{
    if (UI_active_editor == &address_edit)
    {
        UI_active_editor = NULL;
    }
}

// The byte under the mouse, or NO_ADDRESS
static int find_hover_address(const UI_Window* window, float x, float y)
{
    x += BYTES_COLUMN * CHARACTER_WIDTH - CHARACTER_WIDTH / 2.0f;
    const float byte_width = BYTE_CHARACTERS * CHARACTER_WIDTH;
    if (UI_dragging_scrollbar != NULL || !UI_is_mouse_over(window, x, y, ROW_BYTES * byte_width - 1.0f, UI_DEBUGGER_MEMORY_ROWS * ROW_HEIGHT - 1.0f))
    {
        return NO_ADDRESS;
    }

    return top_address + (int)(((float)UI_mouse_y - y) / ROW_HEIGHT) * ROW_BYTES + (int)(((float)UI_mouse_x - x) / byte_width);
}

void UI_debugger_memory_render(const UI_Window* window, float x, float y, float width)
{
    update_views();
    (void)get_view_index();
    set_top_address(top_address);

    if (!UI_debugger_can_edit())
    {
        UI_hex_edit_stop();
    }

    render_header(window, x, y, width);
    y += HEADER_HEIGHT + HEADER_MARGIN;

    render_scrollbar(window, x + width - UI_theme_current->SCROLLBAR_WIDTH, y);

    hover_address = find_hover_address(window, x, y);
    for (int row = 0; row < UI_DEBUGGER_MEMORY_ROWS; row++)
    {
        render_row(top_address + row * ROW_BYTES, x, y + (float)row * ROW_HEIGHT);
    }

    if (UI_is_mouse_over(window, x, y, width, UI_DEBUGGER_MEMORY_ROWS * ROW_HEIGHT))
    {
        UI_set_hover_wheel(NULL, wheel);
        if (hover_address != NO_ADDRESS && is_writable(hover_address))
        {
            UI_set_hover_action(byte_click);
        }
    }
}
