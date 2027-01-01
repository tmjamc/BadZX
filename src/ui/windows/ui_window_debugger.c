#include "ui_window_debugger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "compiler.h"
#include "settings.h"
#include "main.h"
#include "models.h"
#include "memory.h"
#include "z80.h"
#include "ula.h"
#include "debugger.h"
#include "listing.h"
#include "rom_names.h"
#include "shortcuts.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_edit.h"
#include "ui_rect.h"
#include "ui_scrollbar.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define CHARACTER_WIDTH      8.0f
#define ROW_HEIGHT           18.0f
#define GROUP_MARGIN         8.0f
#define BUTTON_GROUP_MARGIN  12.0f

#define CODE_PADDING         4.0f
#define CODE_GUTTER          14.0f // The breakpoints
#define BREAKPOINT_SIZE      10.0f
#define NAME_CHARACTERS      16 // Enough for almost all the names of the ROMs
#define ADDRESS_COLUMN       (NAME_CHARACTERS + 1)
#define INSTRUCTION_COLUMN   (ADDRESS_COLUMN + 19) // After the address and the bytes
#define CODE_CHARACTERS      (ADDRESS_COLUMN + 52)
#define CODE_WIDTH           (CODE_GUTTER + CODE_CHARACTERS * CHARACTER_WIDTH + CODE_PADDING * 2.0f)

#define STATE_CHARACTERS     24
#define STATE_WIDTH          (STATE_CHARACTERS * CHARACTER_WIDTH)
#define STATE_COLUMN_WIDTH   (13.0f * CHARACTER_WIDTH)
#define STATE_ROWS           17
#define STATE_GROUPS         4
#define STATE_HEIGHT         (STATE_ROWS * ROW_HEIGHT + (STATE_GROUPS - 1) * GROUP_MARGIN)

// Each half is in a box
#define BOX_MARGIN           8.0f
#define CODE_BOX_PADDING     4.0f
#define CODE_BOX_SCROLLBAR   10.0f
#define CODE_BOX_WIDTH       (CODE_BOX_PADDING * 2.0f + CODE_WIDTH + CODE_BOX_SCROLLBAR)
#define STATE_BOX_PADDING    12.0f
#define STATE_BOX_TOP        8.0f
#define STATE_BOX_WIDTH      (STATE_BOX_PADDING * 2.0f + STATE_WIDTH)
#define STATE_BOX_HEIGHT     (STATE_BOX_TOP * 2.0f + STATE_HEIGHT)

// The breakpoints, in another box under the state
#define LIST_HEADER_HEIGHT   24.0f
#define LIST_TOP             (STATE_BOX_TOP + LIST_HEADER_HEIGHT + 4.0f)
#define LIST_MIN_ROWS        2
#define LIST_MIN_HEIGHT      (LIST_TOP + LIST_MIN_ROWS * ROW_HEIGHT + STATE_BOX_TOP)
#define REMOVE_WIDTH         20.0f
#define ADDRESS_TEXT_LENGTH  5 // $ and four digits

#define STACK_WORDS          6
#define BANK_COUNT           4
#define BANK_SIZE            0x4000

// The theme: title bar, margins and buttons
#define FRAME_HEIGHT         (29.0f + 16.0f + 24.0f + 8.0f + 16.0f)
#define WINDOW_WIDTH         (16.0f + CODE_BOX_WIDTH + BOX_MARGIN + STATE_BOX_WIDTH + 16.0f)
#define WINDOW_MIN_HEIGHT    (FRAME_HEIGHT + STATE_BOX_HEIGHT + BOX_MARGIN + LIST_MIN_HEIGHT)
#define WINDOW_HEIGHT        (FRAME_HEIGHT + CODE_BOX_PADDING * 2.0f + 26.0f * ROW_HEIGHT)
#define WINDOW_MAX_HEIGHT    2000.0f

#define WHEEL_LINE           40 // Three lines in each step of the wheel
#define NO_ADDRESS           -1
#define TOOLTIP_SIZE         96

static bool is_open = false; // Also read by the thread of the window

static uint16_t top_address = 0;
static int hover_address = NO_ADDRESS;
static UI_Scrollbar scrollbar = { .orientation = 1, .client_size = 0x10000 };

static UI_Scrollbar list_scrollbar = { .orientation = 1 };
static int list_address = NO_ADDRESS; // The breakpoint under the mouse
static char address_text[ADDRESS_TEXT_LENGTH + 1] = "";
static UI_Edit address_edit = { address_text, .max_length = ADDRESS_TEXT_LENGTH };

// The machine in this stop and in the one before, to show what changed
static Z80_Registers registers;
static Z80_Registers previous_registers;
static int64_t stop_tacts;
static int64_t elapsed_tacts;
static bool has_stop = false;

#pragma region Code
static int get_pc(void)
{
    return Main_paused ? Z80_registers.pc.w : LISTING_NO_PC;
}

static bool can_step(void)
{
    return Main_paused && !Main_rzx_seeking;
}

static int get_code_rows(void)
{
    return (int)((UI_window_debugger.height - FRAME_HEIGHT - CODE_BOX_PADDING * 2.0f) / ROW_HEIGHT);
}

static void scroll_code(int lines)
{
    for (; lines > 0; lines--)
    {
        top_address = Listing_get_next(top_address, get_pc());
    }

    for (; lines < 0; lines++)
    {
        top_address = Listing_get_previous(top_address, get_pc());
    }
}

// A block is separated from what is before it
static int get_line_rows(const Listing_Line* line, bool is_first)
{
    return line->starts_block && !is_first ? 2 : 1;
}

// The code only moves if the instruction isn't in view
static void show_address(uint16_t address)
{
    const int rows = get_code_rows();
    Listing_Line line;
    uint16_t line_address = top_address;
    for (int row = 0; row < rows;)
    {
        Listing_get_line(line_address, get_pc(), &line);
        row += get_line_rows(&line, row == 0);
        if (line_address == address && row <= rows)
        {
            return;
        }
        line_address = (uint16_t)(line_address + line.length);
    }

    top_address = address;
    Listing_get_line(address, get_pc(), &line);
    for (int row = get_line_rows(&line, false); row < rows / 3;)
    {
        scroll_code(-1);
        Listing_get_line(top_address, get_pc(), &line);
        row += get_line_rows(&line, false);
    }
}

static void code_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    scroll_code(-delta_y / WHEEL_LINE);
}

static void code_click(void)
{
    Debugger_toggle_breakpoint((uint16_t)hover_address);
}

static void code_right_click(void)
{
    if (can_step())
    {
        Debugger_run_to((uint16_t)hover_address);
        Main_run_debugger();
    }
}

static const float* get_kind_color(Rom_NamesKind kind)
{
    static const float ROUTINE_COLOR[] = { 0.93f, 0.76f, 0.36f, 1.00f };
    static const float LABEL_COLOR[] = { 0.42f, 0.78f, 0.78f, 1.00f };
    static const float DATA_COLOR[] = { 0.56f, 0.76f, 0.46f, 1.00f };

    switch (kind)
    {
        case ROM_NAMES_ROUTINE: return ROUTINE_COLOR;
        case ROM_NAMES_LABEL:   return LABEL_COLOR;
        case ROM_NAMES_CODE:    return UI_theme_current->CONTROLS_TEXT_COLOR;
        default:                return DATA_COLOR;
    }
}

// The bytes are dimmed but in the next instruction, where they would hardly be seen
static void render_line(const Listing_Line* line, bool is_next, float x, float y)
{
    const float* color = is_next ? UI_theme_current->TABLE_ROW_SELECTED_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;
    char text[80];
    if (line->name != NULL)
    {
        snprintf(text, sizeof(text), UI_TEXT_FONT_MONO "%s", line->name);
        UI_text_render_trim(text, x, y, get_kind_color(line->kind), NAME_CHARACTERS * CHARACTER_WIDTH);
    }

    int length = snprintf(text, sizeof(text), UI_TEXT_FONT_MONO "%04X  %s", line->address, is_next ? "" : UI_TEXT_DIM);
    for (int i = 0; i < line->bytes_count; i++)
    {
        length += snprintf(text + length, sizeof(text) - (size_t)length, "%02X ", line->bytes[i]);
    }
    UI_text_render(text, x + ADDRESS_COLUMN * CHARACTER_WIDTH, y, color);

    // A data line of the ROM has its own colour
    x += INSTRUCTION_COLUMN * CHARACTER_WIDTH;
    snprintf(text, sizeof(text), UI_TEXT_FONT_MONO "%s", line->text);
    UI_text_render(text, x, y, is_next || line->kind < ROM_NAMES_BYTES ? color : get_kind_color(line->kind));

    if (line->target != NULL)
    {
        const int column = (int)strlen(line->text) + 1;
        snprintf(text, sizeof(text), UI_TEXT_FONT_MONO "%s", line->target);
        UI_text_render_trim(text, x + (float)column * CHARACTER_WIDTH, y, get_kind_color(line->target_kind), (float)(CODE_CHARACTERS - INSTRUCTION_COLUMN - column) * CHARACTER_WIDTH);
    }
}

static void render_breakpoint(float x, float y, bool is_set)
{
    static const float COLOR[] = { 0.90f, 0.25f, 0.25f, 1.00f };
    static const float HOVER_COLOR[] = { 0.90f, 0.25f, 0.25f, 0.35f }; // Where a click would put it

    const float margin = (ROW_HEIGHT - BREAKPOINT_SIZE) / 2.0f;
    UI_rect_fill(x + CODE_PADDING, y + margin, BREAKPOINT_SIZE, BREAKPOINT_SIZE, BREAKPOINT_SIZE / 2.0f, is_set ? COLOR : HOVER_COLOR);
}

static void render_scrollbar(const UI_Window* window, float x, float y, float height)
{
    scrollbar.x = x;
    scrollbar.y = y;
    scrollbar.parent_size = height;
    (void)UI_scrollbar_update(&scrollbar);

    if (UI_dragging_scrollbar == &scrollbar)
    {
        const uint16_t address = (uint16_t)roundf(scrollbar.client_position / (scrollbar.client_size - scrollbar.parent_size) * 0xffff);
        top_address = Listing_get_start(address, get_pc());
    }
    else
    {
        scrollbar.thumb_position = (float)top_address / 0xffff * (scrollbar.track_size - scrollbar.thumb_size);
    }

    UI_scrollbar_render(window, &scrollbar);
}

static void render_code(const UI_Window* window, float x, float y)
{
    const int rows = get_code_rows();
    const float height = (float)rows * ROW_HEIGHT;
    const bool hover = UI_is_mouse_over(window, x, y, CODE_WIDTH, height) && UI_dragging_scrollbar == NULL;

    render_scrollbar(window, x + CODE_WIDTH + 2.0f, y, height);

    hover_address = NO_ADDRESS;
    const char* trimmed_name = NULL;
    uint16_t address = top_address;
    for (int row = 0; row < rows; row++)
    {
        Listing_Line line;
        Listing_get_line(address, get_pc(), &line);

        row += line.starts_block && row > 0 ? 1 : 0;
        if (row >= rows)
        {
            break;
        }

        const float row_y = y + (float)row * ROW_HEIGHT;
        const bool is_next = address == get_pc();
        if (is_next)
        {
            UI_rect_fill(x, row_y, CODE_WIDTH, ROW_HEIGHT, 0.0f, UI_theme_current->TABLE_ROW_SELECTED_BACKGROUND_COLOR);
        }

        if (hover && UI_mouse_y >= row_y && UI_mouse_y < row_y + ROW_HEIGHT)
        {
            hover_address = address;
            if (line.name != NULL && strlen(line.name) > NAME_CHARACTERS && UI_mouse_x < x + CODE_GUTTER + CODE_PADDING + ADDRESS_COLUMN * CHARACTER_WIDTH)
            {
                trimmed_name = line.name;
            }
            if (!is_next)
            {
                UI_rect_fill(x, row_y, CODE_WIDTH, ROW_HEIGHT, 0.0f, UI_theme_current->LIST_ROW_HOVER_BACKGROUND_COLOR);
            }
        }

        if (Debugger_has_breakpoint(address) || address == hover_address)
        {
            render_breakpoint(x, row_y, Debugger_has_breakpoint(address));
        }

        render_line(&line, is_next, x + CODE_GUTTER + CODE_PADDING, row_y);
        address = (uint16_t)(address + line.length);
    }

    if (hover)
    {
        UI_set_hover_wheel(NULL, code_wheel);
        if (hover_address != NO_ADDRESS)
        {
            UI_set_hover_action(code_click);
            UI_set_hover_right_action(code_right_click);
            if (trimmed_name != NULL)
            {
                UI_set_tooltip(trimmed_name);
            }
        }
    }
}
#pragma endregion

#pragma region State
// The emulation has stopped at another point since the last time
static void update_stop(void)
{
    if (!Main_paused || (has_stop && stop_tacts == ULA_tacts && registers.pc.w == Z80_registers.pc.w))
    {
        return;
    }

    previous_registers = has_stop ? registers : Z80_registers;
    elapsed_tacts = has_stop ? ULA_tacts - stop_tacts : 0;
    registers = Z80_registers;
    stop_tacts = ULA_tacts;
    has_stop = true;

    show_address(Z80_registers.pc.w);
}

static void render_text(const char* text, float x, float y, const float* color)
{
    char line[64];
    snprintf(line, sizeof(line), UI_TEXT_FONT_MONO "%s", text);
    UI_text_render(line, x, y, color);
}

static const float* get_value_color(bool changed)
{
    return !Main_paused ? UI_theme_current->CONTROLS_TEXT_COLOR : changed ? UI_theme_current->LIST_SELECTED_MARK_COLOR : UI_theme_current->CONTROLS_HOVER_TEXT_COLOR;
}

static void render_word(const char* name, uint16_t value, uint16_t previous, float x, float y)
{
    char text[8];
    snprintf(text, sizeof(text), "%04X", value);
    render_text(name, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    render_text(text, x + 4.0f * CHARACTER_WIDTH, y, get_value_color(value != previous));
}

static void render_registers(float x, float* y)
{
    const Z80_Registers* r = &Z80_registers;
    const Z80_Registers* p = &previous_registers;
    const struct
    {
        const char* name;
        uint16_t value;
        uint16_t previous;
    } words[][2] =
    {
        { { "AF", r->af.w, p->af.w }, { "AF'", r->af_.w, p->af_.w } },
        { { "BC", r->bc.w, p->bc.w }, { "BC'", r->bc_.w, p->bc_.w } },
        { { "DE", r->de.w, p->de.w }, { "DE'", r->de_.w, p->de_.w } },
        { { "HL", r->hl.w, p->hl.w }, { "HL'", r->hl_.w, p->hl_.w } },
        { { "IX", r->ix.w, p->ix.w }, { "IY", r->iy.w, p->iy.w } },
        { { "PC", r->pc.w, p->pc.w }, { "SP", r->sp.w, p->sp.w } },
    };

    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
    {
        for (int j = 0; j < 2; j++)
        {
            render_word(words[i][j].name, words[i][j].value, words[i][j].previous, x + (float)j * STATE_COLUMN_WIDTH, *y);
        }
        *y += ROW_HEIGHT;
    }

    // R changes in each instruction
    const uint8_t refresh = (uint8_t)((r->r & 0x7f) | (r->r7 & 0x80));
    char text[24];
    snprintf(text, sizeof(text), "%02X%02X", r->i, refresh);
    render_text("IR", x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    render_text(text, x + 4.0f * CHARACTER_WIDTH, *y, get_value_color(r->i != p->i));
    snprintf(text, sizeof(text), "IM %d %s", r->im, Z80_get_internal_state().halted ? "HALT" : r->iff1 ? "EI" : "DI");
    render_text(text, x + STATE_COLUMN_WIDTH, *y, get_value_color(r->im != p->im || r->iff1 != p->iff1));
    *y += ROW_HEIGHT + GROUP_MARGIN;
}

static void render_flags(float x, float* y)
{
    static const char NAMES[8][2] = { "S", "Z", "5", "H", "3", "P", "N", "C" };

    render_text("F", x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    for (int i = 0; i < 8; i++)
    {
        const uint8_t mask = (uint8_t)(0x80 >> i);
        const bool changed = ((Z80_registers.af.b.l ^ previous_registers.af.b.l) & mask) != 0;
        const float* color = Z80_registers.af.b.l & mask ? get_value_color(changed) : UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
        render_text(NAMES[i], x + (float)(4 + i * 2) * CHARACTER_WIDTH, *y, color);
    }
    *y += ROW_HEIGHT + GROUP_MARGIN;
}

static void render_stack(float x, float y)
{
    render_text("Stack", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    for (int i = 0; i < STACK_WORDS; i++)
    {
        const uint16_t address = (uint16_t)(Z80_registers.sp.w + i * 2);
        const uint16_t value = (uint16_t)(Memory_read(address) | (Memory_read((uint16_t)(address + 1)) << 8));
        char text[16];
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%04X", address);
        render_text(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        snprintf(text, sizeof(text), "%04X", value);
        render_text(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }
}

// Without paging, the numbers of the pages are only of BadZX
static void get_page_text(int bank, char* text, size_t size)
{
    const Memory_Page page = Memory_get_page(bank);
    const char* format = Model_current->paging_enabled ? "%s %d" : "%s";
    switch (page.type)
    {
        case MEMORY_PAGE_ROM:       snprintf(text, size, format, "ROM", page.number); break;
        case MEMORY_PAGE_RAM:       snprintf(text, size, format, "RAM", page.number); break;
        case MEMORY_PAGE_BETA_DISK: snprintf(text, size, "TR-DOS"); break;
        default:                    snprintf(text, size, "-"); break;
    }
}

// With the last values of the paging ports, in the models that have them
static void render_pages(float x, float y)
{
    render_text("Memory", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    char text[16];
    for (int bank = 0; bank < BANK_COUNT; bank++)
    {
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%04X", bank * BANK_SIZE);
        render_text(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        get_page_text(bank, text, sizeof(text));
        render_text(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }

    if (Model_current->paging_enabled)
    {
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%02X%s", Memory_get_paging_7ffd(), Memory_is_paging_locked() ? " lock" : "");
        render_text("7FFD", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        render_text(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }

    if (Model_current->has_port_1ffd)
    {
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%02X", Memory_get_paging_1ffd());
        render_text("1FFD", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        render_text(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }
}

// From the interrupt, and what the last step took
static void render_time(float x, float y)
{
    const int frame_tacts = Model_current->tacts_per_frame;
    char text[32];

    render_text("T", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    snprintf(text, sizeof(text), "%d / %d", (ULA_current_tact - Model_current->interrupt_tact + frame_tacts) % frame_tacts, frame_tacts);
    render_text(text, x + 4.0f * CHARACTER_WIDTH, y, get_value_color(false));

    // It's less than zero if the machine was replaced
    if (Main_paused && elapsed_tacts > 0)
    {
        snprintf(text, sizeof(text), "+%lld", (long long)elapsed_tacts);
        render_text(text, x + 4.0f * CHARACTER_WIDTH, y + ROW_HEIGHT, UI_theme_current->CONTROLS_TEXT_COLOR);
    }
}

static void render_state(float x, float y)
{
    render_registers(x, &y);
    render_flags(x, &y);
    render_stack(x, y);
    render_pages(x + STATE_COLUMN_WIDTH, y);
    render_time(x, y + (float)(STACK_WORDS + 1) * ROW_HEIGHT + GROUP_MARGIN);
}
#pragma endregion

#pragma region Breakpoints
// Hexadecimal, with $ or without it. Returns NO_ADDRESS if it isn't one
static int read_address_text(void)
{
    const char* digits = address_text[0] == '$' ? address_text + 1 : address_text;
    const size_t length = strlen(digits);
    return length > 0 && length <= 4 && strspn(digits, "0123456789abcdefABCDEF") == length ? (int)strtol(digits, NULL, 16) : NO_ADDRESS;
}

static void add_breakpoint(void)
{
    const int address = read_address_text();
    if (address == NO_ADDRESS)
    {
        UI_edit_select_all(&address_edit);
        return;
    }

    if (!Debugger_has_breakpoint((uint16_t)address))
    {
        Debugger_toggle_breakpoint((uint16_t)address);
    }
    show_address((uint16_t)address);
    address_text[0] = 0;
}

static void remove_breakpoint(void)
{
    Debugger_toggle_breakpoint((uint16_t)list_address);
}

static void show_breakpoint(void)
{
    show_address((uint16_t)list_address);
}

static void list_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    UI_scrollbar_scroll(&list_scrollbar, delta_y);
}

static void render_list_row(const UI_Window* window, uint16_t address, float x, float y)
{
    const bool hover = UI_is_mouse_over(window, x, y, STATE_WIDTH, ROW_HEIGHT - 1.0f) && UI_dragging_scrollbar == NULL;
    const float remove_x = x + STATE_WIDTH - REMOVE_WIDTH;
    const bool hover_remove = hover && (float)UI_mouse_x >= remove_x;

    render_breakpoint(x - CODE_PADDING, y, true);

    char text[16];
    snprintf(text, sizeof(text), "%04X", address);
    render_text(text, x + CODE_GUTTER, y, hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR);

    Rom_NamesPlace place;
    if (Rom_names_find(address, &place) && place.start == address && place.name != NULL)
    {
        char name[64];
        const float name_x = x + CODE_GUTTER + 5.0f * CHARACTER_WIDTH;
        snprintf(name, sizeof(name), UI_TEXT_FONT_MONO "%s", place.name);
        UI_text_render_trim(name, name_x, y, get_kind_color(place.kind), remove_x - name_x);
    }

    if (hover)
    {
        list_address = address;
        UI_text_render(UI_TEXT_ICON_CROSS, remove_x, y - 1.0f, hover_remove ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_set_hover_action(hover_remove ? remove_breakpoint : show_breakpoint);
        UI_set_tooltip(hover_remove ? "Remove" : "Show it in the code");
    }
}

static void render_breakpoints(const UI_Window* window, float x, float y, float height)
{
    const float button_x = x + STATE_WIDTH - UI_theme_current->TOOL_BUTTON_SIZE;
    const float edit_x = x + 12.0f * CHARACTER_WIDTH;
    render_text("Breakpoints", x, y + STATE_BOX_TOP + 2.0f, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    float control_x = edit_x;
    float control_y = y + STATE_BOX_TOP;
    address_edit.width = button_x - UI_theme_current->TOOL_BUTTON_MARGIN - edit_x;
    address_edit.height = LIST_HEADER_HEIGHT;
    address_edit.on_accept = add_breakpoint;
    if (UI_edit_render(window, &address_edit, &control_x, &control_y))
    {
        UI_set_tooltip("Address, in hexadecimal");
    }

    control_x = button_x;
    control_y = y + STATE_BOX_TOP;
    const uint16_t flags = (uint16_t)(UI_SMALL_BUTTON | (read_address_text() != NO_ADDRESS ? 0 : UI_BUTTON_DISABLED));
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_ADD, .flags = flags, .click = add_breakpoint }, "Add a breakpoint at this address", &control_x, &control_y);

    y += LIST_TOP;
    const int rows = (int)((height - LIST_TOP - STATE_BOX_TOP) / ROW_HEIGHT);
    if (Debugger_breakpoint_count == 0)
    {
        UI_text_render("Click a line of the code", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        return;
    }

    list_scrollbar.x = x + STATE_WIDTH + 3.0f;
    list_scrollbar.y = y;
    list_scrollbar.parent_size = (float)rows * ROW_HEIGHT;
    list_scrollbar.client_size = (float)Debugger_breakpoint_count * ROW_HEIGHT;
    UI_scrollbar_render(window, &list_scrollbar);

    // By whole rows
    int skipped = (int)roundf(list_scrollbar.client_position / ROW_HEIGHT);
    int row = 0;
    for (int address = Debugger_find_breakpoint(0); address >= 0 && row < rows; address = Debugger_find_breakpoint(address + 1))
    {
        if (skipped > 0)
        {
            skipped--;
            continue;
        }
        render_list_row(window, (uint16_t)address, x, y + (float)row * ROW_HEIGHT);
        row++;
    }

    if (UI_is_mouse_over(window, x, y, STATE_WIDTH + STATE_BOX_PADDING, (float)rows * ROW_HEIGHT))
    {
        UI_set_hover_wheel(NULL, list_wheel);
    }
}
#pragma endregion

#pragma region Buttons
static void step_into(void)
{
    Debugger_step_into();
    Main_run_debugger();
}

static void step_over(void)
{
    Debugger_step_over();
    Main_run_debugger();
}

static void step_out(void)
{
    Debugger_step_out();
    Main_run_debugger();
}

// Also while a step takes long: it's forgotten
static void go_on(void)
{
    Debugger_continue();
    Main_set_paused(false);
}

static void show_pc_click(void)
{
    show_address(Z80_registers.pc.w);
}

void UI_window_debugger_run(Shortcuts_Action action)
{
    if (UI_modal_count || !is_open || Main_rzx_seeking)
    {
        return;
    }

    if (action == SHORTCUTS_ACTION_DEBUGGER_CONTINUE)
    {
        go_on();
        return;
    }

    if (!can_step())
    {
        return;
    }

    switch (action)
    {
        case SHORTCUTS_ACTION_DEBUGGER_STEP_INTO: step_into(); break;
        case SHORTCUTS_ACTION_DEBUGGER_STEP_OVER: step_over(); break;
        case SHORTCUTS_ACTION_DEBUGGER_STEP_OUT:  step_out(); break;
        default: break;
    }
}

static void render_button(const UI_Window* window, const char* icon, const char* name, Shortcuts_Action action, bool enabled, void(*click)(void), float* x, float y)
{
    static char tooltip[TOOLTIP_SIZE];

    char text[TOOLTIP_SIZE];
    char shortcut[SHORTCUTS_TEXT_SIZE] = "";
    if (action != SHORTCUTS_ACTION_NONE)
    {
        Shortcuts_get_text(Settings_current.shortcuts[action], shortcut, sizeof(shortcut));
    }
    snprintf(text, sizeof(text), shortcut[0] ? "%s (%s)" : "%s", name, shortcut);

    // Kept until the end of the frame, and only for the one under the mouse
    if (UI_tool_button_render(window, &(UI_Button){ .text = icon, .flags = (uint16_t)(UI_SMALL_BUTTON | (enabled ? 0 : UI_BUTTON_DISABLED)), .click = click }, tooltip, x, &y))
    {
        memcpy(tooltip, text, sizeof(tooltip));
    }
    *x += UI_theme_current->TOOL_BUTTON_MARGIN;
}

static void render_buttons(const UI_Window* window, float x, float y, float width)
{
    const float group_margin = BUTTON_GROUP_MARGIN - UI_theme_current->TOOL_BUTTON_MARGIN;
    const char* state = Main_paused ? "Stopped" : "Running";
    UI_text_render(state, x + width - UI_text_width(state), y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    if (Main_paused)
    {
        render_button(window, UI_TEXT_ICON_PLAY, "Continue", SHORTCUTS_ACTION_DEBUGGER_CONTINUE, can_step(), go_on, &x, y);
    }
    else
    {
        render_button(window, UI_TEXT_ICON_PAUSE, "Stop", SHORTCUTS_ACTION_DEBUGGER, true, Main_stop_in_debugger, &x, y);
    }
    x += group_margin;

    render_button(window, UI_TEXT_ICON_STEP_INTO, "Step into: one instruction", SHORTCUTS_ACTION_DEBUGGER_STEP_INTO, can_step(), step_into, &x, y);
    render_button(window, UI_TEXT_ICON_STEP_OVER, "Step over: a CALL with its whole routine", SHORTCUTS_ACTION_DEBUGGER_STEP_OVER, can_step(), step_over, &x, y);
    render_button(window, UI_TEXT_ICON_STEP_OUT, "Step out: until the routine returns", SHORTCUTS_ACTION_DEBUGGER_STEP_OUT, can_step(), step_out, &x, y);
    x += group_margin;

    char name[TOOLTIP_SIZE];
    snprintf(name, sizeof(name), "Remove all the breakpoints: %d", Debugger_breakpoint_count);
    render_button(window, UI_TEXT_ICON_CROSS, name, SHORTCUTS_ACTION_NONE, Debugger_breakpoint_count > 0, Debugger_remove_breakpoints, &x, y);
    render_button(window, UI_TEXT_ICON_SEARCH, "Show the next instruction", SHORTCUTS_ACTION_NONE, true, show_pc_click, &x, y);
}
#pragma endregion

static void render_box(float x, float y, float width, float height)
{
    UI_rect_render(x, y, width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
}

static void render(UI_Window* window)
{
    update_stop();

    if (!UI_window_render(window))
    {
        return;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    const float x = window->x + padding;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding;

    render_buttons(window, x, y, window->width - padding * 2.0f);
    y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;

    const float box_height = window->y + window->height - padding - y;
    const float state_x = x + CODE_BOX_WIDTH + BOX_MARGIN;
    render_box(x, y, CODE_BOX_WIDTH, box_height);
    render_box(state_x, y, STATE_BOX_WIDTH, STATE_BOX_HEIGHT);
    const float list_y = y + STATE_BOX_HEIGHT + BOX_MARGIN;
    const float list_height = window->y + window->height - padding - list_y;
    render_box(state_x, list_y, STATE_BOX_WIDTH, list_height);

    render_code(window, x + CODE_BOX_PADDING, y + CODE_BOX_PADDING);
    render_state(state_x + STATE_BOX_PADDING, y + STATE_BOX_TOP);
    render_breakpoints(window, state_x + STATE_BOX_PADDING, list_y, list_height);
}

// What it had stopped goes on. The breakpoints stay, but without the window they don't stop
static void on_close(void)
{
    is_open = false;
    UI_window_save_layout(&UI_window_debugger, &Settings_current.windows.debugger);
    if (UI_active_editor == &address_edit)
    {
        UI_active_editor = NULL;
    }

    Debugger_enable_breakpoints(false);
    const bool stopped = Debugger_stopped;
    Debugger_continue();
    if (stopped)
    {
        Main_set_paused(false);
    }
}

UI_Window UI_window_debugger =
{
    "Debugger", 0.0f, 0.0f, WINDOW_WIDTH, WINDOW_HEIGHT,
    0,
    render, on_close,
    WINDOW_WIDTH, WINDOW_MIN_HEIGHT, WINDOW_WIDTH, WINDOW_MAX_HEIGHT
};

void UI_window_debugger_open(void)
{
    has_stop = false;
    Debugger_enable_breakpoints(true);

    if (!UI_window_restore_layout(&UI_window_debugger, &Settings_current.windows.debugger))
    {
        UI_window_debugger.height = max(WINDOW_MIN_HEIGHT, min(WINDOW_HEIGHT, UI_viewport_height));
        UI_window_debugger.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    }

    show_address(Z80_registers.pc.w);
    UI_window_open(&UI_window_debugger);
    is_open = true;
}

void UI_window_debugger_show(void)
{
    if (is_open && !UI_modal_count)
    {
        UI_window_open(&UI_window_debugger);
    }
}

bool UI_window_debugger_is_stopped(void)
{
    return is_open && Main_paused;
}

bool UI_window_debugger_has_keys(void)
{
    // A step runs without the pause for a moment
    return is_open && !UI_modal_count && (Main_paused || Debugger_has_order());
}
