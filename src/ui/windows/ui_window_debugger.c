#include "ui_window_debugger.h"

#include <stdio.h>
#include <stddef.h>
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
#include "rewind.h"
#include "spectrum.h"
#include "listing.h"
#include "rom_names.h"
#include "shortcuts.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_dropdown.h"
#include "ui_edit.h"
#include "ui_hex_edit.h"
#include "ui_rect.h"
#include "ui_scrollbar.h"
#include "ui_debugger_memory.h"
#include "ui_window_memory_search.h"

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
#define STATE_ROWS           18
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

// The memory, in another box under the code
#define MEMORY_PADDING       8.0f
#define MEMORY_BOX_RIGHT     6.0f // After the scroll bar, as in the code
#define MEMORY_BOX_HEIGHT    (MEMORY_PADDING * 2.0f + UI_DEBUGGER_MEMORY_HEIGHT)

// The breakpoints, in another box under the state
#define LIST_HEADER_HEIGHT   28.0f
#define KIND_WIDTH           96.0f
#define LIST_TOP             (STATE_BOX_TOP + LIST_HEADER_HEIGHT + 4.0f)
#define LIST_MIN_ROWS        2
#define LIST_MIN_HEIGHT      (LIST_TOP + LIST_MIN_ROWS * ROW_HEIGHT + STATE_BOX_TOP)
#define REMOVE_WIDTH         20.0f
#define ADDRESS_TEXT_LENGTH  5 // $ and four digits
#define LOW_PORT_DIGITS      2

#define STACK_WORDS          6
#define BANK_COUNT           4
#define BANK_SIZE            0x4000

// The theme: title bar, margins and buttons
#define FRAME_HEIGHT         (29.0f + 16.0f + 24.0f + 8.0f + 16.0f)
#define WINDOW_WIDTH         (16.0f + CODE_BOX_WIDTH + BOX_MARGIN + STATE_BOX_WIDTH + 16.0f)
#define WINDOW_MIN_HEIGHT    (FRAME_HEIGHT + STATE_BOX_HEIGHT + BOX_MARGIN + LIST_MIN_HEIGHT)
#define WINDOW_HEIGHT        (FRAME_HEIGHT + CODE_BOX_PADDING * 2.0f + 24.0f * ROW_HEIGHT + BOX_MARGIN + MEMORY_BOX_HEIGHT)
#define WINDOW_MAX_HEIGHT    2000.0f

#define WHEEL_LINE           40 // Three lines in each step of the wheel
#define NO_ADDRESS           -1
#define TOOLTIP_SIZE         96

static bool is_open = false; // Also read by the thread of the window

static uint16_t top_address = 0;
static int hover_address = NO_ADDRESS;
static UI_Scrollbar scrollbar = { .orientation = 1, .client_size = 0x10000 };

static UI_Scrollbar list_scrollbar = { .orientation = 1 };
static int list_index = 0; // The breakpoint under the mouse
static int new_kind = DEBUGGER_BREAKPOINT_EXECUTE;
static char address_text[ADDRESS_TEXT_LENGTH + 1] = "";
static UI_Edit address_edit = { address_text, .max_length = ADDRESS_TEXT_LENGTH };

// The machine in this stop and in the one before, to show what changed
static Z80_Registers registers;
static Z80_Registers previous_registers;
static int64_t stop_tacts;
static int64_t stop_contended_tacts;
static int64_t elapsed_tacts;
static int64_t elapsed_contended_tacts; // Of them
static bool has_stop = false;
static int hover_index = 0; // The register or the flag under the mouse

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
    return (int)((UI_window_debugger.height - FRAME_HEIGHT - CODE_BOX_PADDING * 2.0f - BOX_MARGIN - MEMORY_BOX_HEIGHT) / ROW_HEIGHT);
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
    elapsed_contended_tacts = has_stop ? min(ULA_contended_tacts - stop_contended_tacts, elapsed_tacts) : 0;
    registers = Z80_registers;
    stop_tacts = ULA_tacts;
    stop_contended_tacts = ULA_contended_tacts;
    has_stop = true;

    show_address(Z80_registers.pc.w);
}

static const float* get_value_color(bool changed)
{
    return !Main_paused ? UI_theme_current->CONTROLS_TEXT_COLOR : changed ? UI_theme_current->LIST_SELECTED_MARK_COLOR : UI_theme_current->CONTROLS_HOVER_TEXT_COLOR;
}

#define REGISTER_COUNT (sizeof(REGISTERS) / sizeof(REGISTERS[0]))
#define REGISTER_IR    ((int)REGISTER_COUNT)

// In the order of the window, two in each row
static const struct
{
    const char* name;
    size_t offset;
} REGISTERS[] =
{
    { "AF", offsetof(Z80_Registers, af) }, { "AF'", offsetof(Z80_Registers, af_) },
    { "BC", offsetof(Z80_Registers, bc) }, { "BC'", offsetof(Z80_Registers, bc_) },
    { "DE", offsetof(Z80_Registers, de) }, { "DE'", offsetof(Z80_Registers, de_) },
    { "HL", offsetof(Z80_Registers, hl) }, { "HL'", offsetof(Z80_Registers, hl_) },
    { "IX", offsetof(Z80_Registers, ix) }, { "IY", offsetof(Z80_Registers, iy) },
    { "PC", offsetof(Z80_Registers, pc) }, { "SP", offsetof(Z80_Registers, sp) },
};

// R is a counter of 7 bits, with its bit 7 apart
static uint16_t get_register(const Z80_Registers* r, int index)
{
    if (index == REGISTER_IR)
    {
        return (uint16_t)((r->i << 8) | (r->r & 0x7f) | (r->r7 & 0x80));
    }

    return ((const Z80_RegisterPair*)((const uint8_t*)r + REGISTERS[index].offset))->w;
}

// What the user changes isn't a change of the next step
static void keep_registers(void)
{
    registers = Z80_registers;
}

static void write_register(int index, uint16_t value)
{
    if (!UI_debugger_can_edit())
    {
        return;
    }

    if (index == REGISTER_IR)
    {
        Z80_registers.i = (uint8_t)(value >> 8);
        Z80_registers.r = (uint8_t)value;
        Z80_registers.r7 = (uint8_t)value;
    }
    else
    {
        ((Z80_RegisterPair*)((uint8_t*)&Z80_registers + REGISTERS[index].offset))->w = value;
    }
    keep_registers();

    // It was waiting in a HALT, or had already read an opcode
    if (index != REGISTER_IR && REGISTERS[index].offset == offsetof(Z80_Registers, pc))
    {
        Z80_InternalState state = Z80_get_internal_state();
        state.halted = false;
        state.retry_opcode = false;
        Z80_set_internal_state(&state);
        show_address(value);
    }
}

static void register_click(void)
{
    UI_hex_edit_start(write_register, hover_index, 4, NULL);
}

static void register_right_click(void)
{
    UI_debugger_memory_show(get_register(&Z80_registers, hover_index));
}

static void flag_click(void)
{
    Z80_registers.af.b.l ^= (uint8_t)(0x80 >> hover_index);
    keep_registers();
}

static void interrupt_mode_click(void)
{
    Z80_registers.im = (uint8_t)((Z80_registers.im + 1) % 3);
    keep_registers();
}

static void interrupt_enable_click(void)
{
    Z80_registers.iff1 = !Z80_registers.iff1;
    Z80_registers.iff2 = Z80_registers.iff1;
    keep_registers();
}

// Lightens a value that can be changed, if the mouse is over it
static bool render_hover(const UI_Window* window, float x, float y, int characters, void(*click)(void))
{
    const float width = (float)characters * CHARACTER_WIDTH + 4.0f;
    const bool hover = UI_is_mouse_over(window, x - 2.0f, y, width - 1.0f, ROW_HEIGHT - 1.0f) && UI_dragging_scrollbar == NULL;
    if (hover && UI_debugger_can_edit())
    {
        UI_rect_fill(x - 2.0f, y, width, ROW_HEIGHT, 2.0f, UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR);
        UI_set_hover_action(click);
    }
    return hover;
}

static void render_register(const UI_Window* window, int index, float x, float y)
{
    const uint16_t value = get_register(&Z80_registers, index);
    UI_text_render_mono(index == REGISTER_IR ? "IR" : REGISTERS[index].name, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += 4.0f * CHARACTER_WIDTH;
    if (UI_hex_edit_is_active(write_register, index))
    {
        UI_hex_edit_render(value, x, y);
        return;
    }

    if (render_hover(window, x, y, 4, register_click))
    {
        hover_index = index;
        UI_set_hover_right_action(register_right_click);
        UI_set_tooltip("Right click: show it in the memory");
    }

    // R changes in each instruction
    const uint16_t mask = index == REGISTER_IR ? 0xff00 : 0xffff;
    char text[8];
    snprintf(text, sizeof(text), "%04X", value);
    UI_text_render_mono(text, x, y, get_value_color(((value ^ get_register(&previous_registers, index)) & mask) != 0));
}

static void render_registers(const UI_Window* window, float x, float* y)
{
    for (int i = 0; i < (int)REGISTER_COUNT; i++)
    {
        render_register(window, i, x + (float)(i % 2) * STATE_COLUMN_WIDTH, *y + (float)(i / 2) * ROW_HEIGHT);
    }
    *y += (float)(REGISTER_COUNT / 2) * ROW_HEIGHT;
    render_register(window, REGISTER_IR, x, *y);

    const Z80_Registers* r = &Z80_registers;
    const Z80_Registers* p = &previous_registers;
    const bool halted = Z80_get_internal_state().halted;
    x += STATE_COLUMN_WIDTH;
    char text[8];
    snprintf(text, sizeof(text), "IM %d", r->im);
    (void)render_hover(window, x, *y, 4, interrupt_mode_click);
    UI_text_render_mono(text, x, *y, get_value_color(r->im != p->im));

    x += 5.0f * CHARACTER_WIDTH;
    if (!halted)
    {
        (void)render_hover(window, x, *y, 2, interrupt_enable_click);
    }
    UI_text_render_mono(halted ? "HALT" : r->iff1 ? "EI" : "DI", x, *y, get_value_color(r->iff1 != p->iff1));
    *y += ROW_HEIGHT + GROUP_MARGIN;
}

static void render_flags(const UI_Window* window, float x, float* y)
{
    static const char NAMES[8][2] = { "S", "Z", "5", "H", "3", "P", "N", "C" };

    UI_text_render_mono("F", x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    for (int i = 0; i < 8; i++)
    {
        const uint8_t mask = (uint8_t)(0x80 >> i);
        const bool changed = ((Z80_registers.af.b.l ^ previous_registers.af.b.l) & mask) != 0;
        const float* color = Z80_registers.af.b.l & mask ? get_value_color(changed) : UI_theme_current->CONTROLS_DIM_TEXT_COLOR;
        const float flag_x = x + (float)(4 + i * 2) * CHARACTER_WIDTH;
        if (render_hover(window, flag_x, *y, 1, flag_click))
        {
            hover_index = i;
        }
        UI_text_render_mono(NAMES[i], flag_x, *y, color);
    }
    *y += ROW_HEIGHT + GROUP_MARGIN;
}

static void render_stack(float x, float y)
{
    UI_text_render_mono("Stack", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    for (int i = 0; i < STACK_WORDS; i++)
    {
        const uint16_t address = (uint16_t)(Z80_registers.sp.w + i * 2);
        const uint16_t value = (uint16_t)(Memory_read(address) | (Memory_read((uint16_t)(address + 1)) << 8));
        char text[16];
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%04X", address);
        UI_text_render_mono(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        snprintf(text, sizeof(text), "%04X", value);
        UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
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
    UI_text_render_mono("Memory", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    char text[16];
    for (int bank = 0; bank < BANK_COUNT; bank++)
    {
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%04X", bank * BANK_SIZE);
        UI_text_render_mono(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        get_page_text(bank, text, sizeof(text));
        UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }

    if (Model_current->paging_enabled)
    {
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%02X%s", Memory_get_paging_7ffd(), Memory_is_paging_locked() ? " lock" : "");
        UI_text_render_mono("7FFD", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }

    if (Model_current->has_port_1ffd)
    {
        y += ROW_HEIGHT;
        snprintf(text, sizeof(text), "%02X", Memory_get_paging_1ffd());
        UI_text_render_mono("1FFD", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }
}

// From the interrupt, what the last step took without the contention and the contention, and the pixel that is being drawn, from the top left corner of the screen
static void render_time(float x, float y)
{
    char text[32];

    UI_text_render_mono("T", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    snprintf(text, sizeof(text), "%d / %d", Debugger_get_tact(), Model_current->tacts_per_frame);
    UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));

    // It's less than zero if the machine was replaced
    if (Main_paused && elapsed_tacts > 0)
    {
        const int length = snprintf(text, sizeof(text), "+%lld", (long long)(elapsed_tacts - elapsed_contended_tacts));
        UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y + ROW_HEIGHT, UI_THEME_COLOR_SPECTRUM_GREEN);

        if (elapsed_contended_tacts > 0)
        {
            snprintf(text, sizeof(text), "+%lld", (long long)elapsed_contended_tacts);
            UI_text_render_mono(text, x + (float)(5 + length + 1) * CHARACTER_WIDTH, y + ROW_HEIGHT, UI_THEME_COLOR_DARK_ORANGE);
        }
    }

    y += 2.0f * ROW_HEIGHT;
    int beam_x;
    int beam_y;
    UI_text_render_mono("Beam", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    if (ULA_get_beam_position(&beam_x, &beam_y))
    {
        snprintf(text, sizeof(text), "%d, %d", beam_x - ULA_FRAME_BORDER, beam_y - ULA_FRAME_BORDER);
        UI_text_render_mono(text, x + 5.0f * CHARACTER_WIDTH, y, get_value_color(false));
    }
    else
    {
        UI_text_render_mono("not visible", x + 5.0f * CHARACTER_WIDTH, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    }
}

static void render_state(const UI_Window* window, float x, float y)
{
    render_registers(window, x, &y);
    render_flags(window, x, &y);
    render_stack(x, y);
    render_pages(x + STATE_COLUMN_WIDTH, y);
    render_time(x, y + (float)(STACK_WORDS + 1) * ROW_HEIGHT + GROUP_MARGIN);
}
#pragma endregion

#pragma region Breakpoints
static const char* get_kind_name(int kind)
{
    static const char* const NAMES[] = { "Run", "Read", "Write", "Port in", "Port out", "Interrupt", "T-state" };
    return NAMES[kind];
}

static void select_kind(int kind)
{
    new_kind = kind;
}

// In decimal, as in the state. UI_HEX_NO_VALUE if it isn't a T-state of the frame of this model
static int read_tact(void)
{
    const size_t length = strlen(address_text);
    const int tact = length > 0 && strspn(address_text, "0123456789") == length ? atoi(address_text) : UI_HEX_NO_VALUE;
    return tact < Model_current->tacts_per_frame ? tact : UI_HEX_NO_VALUE;
}

static int read_new_value(void)
{
    switch (new_kind)
    {
        case DEBUGGER_BREAKPOINT_INTERRUPT: return 0;
        case DEBUGGER_BREAKPOINT_TACT:      return read_tact();
        default:                            return UI_hex_read(address_text);
    }
}

// A port with one or two digits is any one with that low byte, as most of the devices only look at some of its bits
static void add_breakpoint(void)
{
    const int value = read_new_value();
    if (value == UI_HEX_NO_VALUE)
    {
        UI_edit_select_all(&address_edit);
        return;
    }

    const bool is_port = new_kind == DEBUGGER_BREAKPOINT_IN || new_kind == DEBUGGER_BREAKPOINT_OUT;
    const size_t digits = strlen(address_text) - (address_text[0] == '$' ? 1 : 0);
    const bool is_tact = new_kind == DEBUGGER_BREAKPOINT_TACT;
    Debugger_add_breakpoint((Debugger_Breakpoint){ (Debugger_BreakpointKind)new_kind, is_tact ? 0 : (uint16_t)value, is_port && digits <= LOW_PORT_DIGITS, is_tact ? value : 0 });
    if (new_kind == DEBUGGER_BREAKPOINT_EXECUTE)
    {
        show_address((uint16_t)value);
    }
    address_text[0] = 0;
}

static void remove_breakpoint(void)
{
    Debugger_remove_breakpoint(list_index);
}

static bool is_memory_kind(Debugger_BreakpointKind kind)
{
    return kind == DEBUGGER_BREAKPOINT_READ || kind == DEBUGGER_BREAKPOINT_WRITE;
}

static void show_breakpoint(void)
{
    const Debugger_Breakpoint breakpoint = Debugger_get_breakpoint(list_index);
    if (is_memory_kind(breakpoint.kind))
    {
        UI_debugger_memory_show(breakpoint.address);
    }
    else
    {
        show_address(breakpoint.address);
    }
}

static void list_wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;

    UI_scrollbar_scroll(&list_scrollbar, delta_y);
}

static void render_list_row(const UI_Window* window, int index, float x, float y)
{
    const Debugger_Breakpoint breakpoint = Debugger_get_breakpoint(index);
    const bool is_code = breakpoint.kind == DEBUGGER_BREAKPOINT_EXECUTE;
    const bool hover = UI_is_mouse_over(window, x, y, STATE_WIDTH, ROW_HEIGHT - 1.0f) && UI_dragging_scrollbar == NULL;
    const float remove_x = x + STATE_WIDTH - REMOVE_WIDTH;
    const bool hover_remove = hover && (float)UI_mouse_x >= remove_x;
    const float* color = hover ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_TEXT_COLOR;

    render_breakpoint(x - CODE_PADDING, y, true);

    const float address_x = x + CODE_GUTTER;
    const float name_x = address_x + 5.0f * CHARACTER_WIDTH;
    if (breakpoint.kind == DEBUGGER_BREAKPOINT_INTERRUPT)
    {
        UI_text_render_mono(get_kind_name(breakpoint.kind), address_x, y, color);
    }
    else if (breakpoint.kind == DEBUGGER_BREAKPOINT_TACT)
    {
        char text[16];
        snprintf(text, sizeof(text), "%d", breakpoint.tact);
        UI_text_render_mono(text, address_x, y, color);
        UI_text_render_mono(get_kind_name(breakpoint.kind), name_x + CHARACTER_WIDTH, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    }
    else
    {
        char text[8];
        snprintf(text, sizeof(text), breakpoint.any_high_byte ? "%02X" : "%04X", breakpoint.address);
        UI_text_render_mono(text, address_x, y, color);
        if (!is_code)
        {
            UI_text_render_mono(get_kind_name(breakpoint.kind), name_x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        }
    }

    Rom_NamesPlace place;
    if (is_code && Rom_names_find(breakpoint.address, &place) && place.start == breakpoint.address && place.name != NULL)
    {
        char name[64];
        snprintf(name, sizeof(name), UI_TEXT_FONT_MONO "%s", place.name);
        UI_text_render_trim(name, name_x, y, get_kind_color(place.kind), remove_x - name_x);
    }

    if (hover)
    {
        list_index = index;
        UI_text_render(UI_TEXT_ICON_CROSS, remove_x, y - 1.0f, hover_remove ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        if (hover_remove)
        {
            UI_set_hover_action(remove_breakpoint);
            UI_set_tooltip("Remove");
        }
        else if (is_code || is_memory_kind(breakpoint.kind))
        {
            UI_set_hover_action(show_breakpoint);
            UI_set_tooltip(is_code ? "Show it in the code" : "Show it in the memory");
        }
    }
}

static void render_breakpoints(const UI_Window* window, float x, float y, float height)
{
    const bool is_interrupt = new_kind == DEBUGGER_BREAKPOINT_INTERRUPT;
    const bool is_port = new_kind == DEBUGGER_BREAKPOINT_IN || new_kind == DEBUGGER_BREAKPOINT_OUT;
    const float button_x = x + STATE_WIDTH - UI_theme_current->TOOL_BUTTON_SIZE;

    float control_x = x;
    float control_y = y + STATE_BOX_TOP;
    if (UI_dropdown_render(window, &(UI_Dropdown){ KIND_WIDTH, 0, DEBUGGER_BREAKPOINT_COUNT, new_kind, get_kind_name, select_kind }, &control_x, &control_y))
    {
        UI_set_tooltip("What the new breakpoint stops at");
    }

    control_x += UI_theme_current->TOOL_BUTTON_MARGIN;
    address_edit.width = button_x - UI_theme_current->TOOL_BUTTON_MARGIN - control_x;
    address_edit.height = LIST_HEADER_HEIGHT;
    address_edit.flags = is_interrupt ? UI_EDIT_DISABLED : 0;
    address_edit.on_accept = add_breakpoint;
    if (UI_edit_render(window, &address_edit, &control_x, &control_y) && !is_interrupt)
    {
        UI_set_tooltip(is_port ? "Port, in hexadecimal. Two digits: only its low byte" :
                       new_kind == DEBUGGER_BREAKPOINT_TACT ? "T-state from the interrupt, in decimal" : "Address, in hexadecimal");
    }

    control_x = button_x;
    control_y = y + STATE_BOX_TOP + (LIST_HEADER_HEIGHT - UI_theme_current->TOOL_BUTTON_SIZE) / 2.0f;
    const uint16_t flags = (uint16_t)(UI_SMALL_BUTTON | (read_new_value() != UI_HEX_NO_VALUE ? 0 : UI_BUTTON_DISABLED));
    UI_tool_button_render(window, &(UI_Button){ .text = UI_TEXT_ICON_ADD, .flags = flags, .click = add_breakpoint }, "Add a breakpoint", &control_x, &control_y);

    y += LIST_TOP;
    const int rows = (int)((height - LIST_TOP - STATE_BOX_TOP) / ROW_HEIGHT);
    if (Debugger_breakpoint_count == 0)
    {
        UI_text_render("(No breakpoints)", x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        return;
    }

    list_scrollbar.x = x + STATE_WIDTH + 3.0f;
    list_scrollbar.y = y;
    list_scrollbar.parent_size = (float)rows * ROW_HEIGHT;
    list_scrollbar.client_size = (float)Debugger_breakpoint_count * ROW_HEIGHT;
    UI_scrollbar_render(window, &list_scrollbar);

    // By whole rows
    const int first = (int)roundf(list_scrollbar.client_position / ROW_HEIGHT);
    for (int row = 0; row < rows && first + row < Debugger_breakpoint_count; row++)
    {
        render_list_row(window, first + row, x, y + (float)row * ROW_HEIGHT);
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

// Not while the rewind shows its states
static bool can_step_back(void)
{
    return can_step() && !Main_rewinding && Rewind_get_step_count() > 0;
}

static void step_back(void)
{
    if (can_step_back())
    {
        Spectrum_step_back();
    }
}

// Also while a step takes long: it's forgotten
static void go_on(void)
{
    if (Main_paused)
    {
        Spectrum_save_step();
    }
    Debugger_continue();
    Main_set_paused(false);
}

static void show_pc_click(void)
{
    show_address(Z80_registers.pc.w);
}

// If it's already open, it can be under this window
static void show_memory_search(void)
{
    if (UI_window_find_index(&UI_window_memory_search) != -1)
    {
        UI_window_open(&UI_window_memory_search);
    }
    else
    {
        UI_window_memory_search_open();
    }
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
        case SHORTCUTS_ACTION_DEBUGGER_STEP_BACK: step_back(); break;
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

// What has stopped it, with the address or the whole port that was used
static void get_state_text(char* text, size_t size)
{
    const Debugger_Breakpoint* reason = Main_paused ? Debugger_get_reason() : NULL;
    if (reason == NULL || reason->kind == DEBUGGER_BREAKPOINT_EXECUTE)
    {
        snprintf(text, size, "%s", Main_paused ? "Stopped" : "Running");
    }
    else if (reason->kind == DEBUGGER_BREAKPOINT_INTERRUPT)
    {
        snprintf(text, size, "Stopped: interrupt");
    }
    else if (reason->kind == DEBUGGER_BREAKPOINT_TACT)
    {
        snprintf(text, size, "Stopped: T-state %d", reason->tact);
    }
    else
    {
        static const char* const ACTIONS[] = { "run", "read", "write", "port in", "port out" };
        snprintf(text, size, "Stopped: %s %04X", ACTIONS[reason->kind], reason->address);
    }
}

static void render_buttons(const UI_Window* window, float x, float y, float width)
{
    const float group_margin = BUTTON_GROUP_MARGIN - UI_theme_current->TOOL_BUTTON_MARGIN;
    char state[40];
    get_state_text(state, sizeof(state));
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
    render_button(window, UI_TEXT_ICON_STEP_BACK, "Step back: undo the last step", SHORTCUTS_ACTION_DEBUGGER_STEP_BACK, can_step_back(), step_back, &x, y);
    x += group_margin;

    char name[TOOLTIP_SIZE];
    snprintf(name, sizeof(name), "Remove all the breakpoints: %d", Debugger_breakpoint_count);
    render_button(window, UI_TEXT_ICON_CROSS, name, SHORTCUTS_ACTION_NONE, Debugger_breakpoint_count > 0, Debugger_remove_breakpoints, &x, y);
    render_button(window, UI_TEXT_ICON_MY_LOCATION, "Go to current instruction", SHORTCUTS_ACTION_NONE, true, show_pc_click, &x, y);
    render_button(window, UI_TEXT_ICON_SEARCH, "Memory search", SHORTCUTS_ACTION_NONE, true, show_memory_search, &x, y);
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
    const float code_height = box_height - BOX_MARGIN - MEMORY_BOX_HEIGHT;
    const float memory_y = y + code_height + BOX_MARGIN;
    render_box(x, y, CODE_BOX_WIDTH, code_height);
    render_box(x, memory_y, CODE_BOX_WIDTH, MEMORY_BOX_HEIGHT);
    render_box(state_x, y, STATE_BOX_WIDTH, STATE_BOX_HEIGHT);
    const float list_y = y + STATE_BOX_HEIGHT + BOX_MARGIN;
    const float list_height = window->y + window->height - padding - list_y;
    render_box(state_x, list_y, STATE_BOX_WIDTH, list_height);

    render_code(window, x + CODE_BOX_PADDING, y + CODE_BOX_PADDING);
    UI_debugger_memory_render(window, x + MEMORY_PADDING, memory_y + MEMORY_PADDING, CODE_BOX_WIDTH - MEMORY_PADDING - MEMORY_BOX_RIGHT);
    render_state(window, state_x + STATE_BOX_PADDING, y + STATE_BOX_TOP);
    render_breakpoints(window, state_x + STATE_BOX_PADDING, list_y, list_height);
}

// What it had stopped goes on, unless it was already paused. The breakpoints stay, but without the window they don't stop
static void on_close(void)
{
    is_open = false;
    UI_window_save_layout(&UI_window_debugger, &Settings_current.windows.debugger);
    if (UI_active_editor == &address_edit)
    {
        UI_active_editor = NULL;
    }
    UI_hex_edit_stop();
    UI_debugger_memory_close();

    Rewind_forget_steps();
    Debugger_enable_breakpoints(false);
    const bool stopped = Debugger_stopped;
    Debugger_continue();
    if (stopped && !Main_paused_before_debugger)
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

// In the other pauses, as the ones of a menu or of the user, the frame has ended
bool UI_window_debugger_has_stopped_frame(void)
{
    return UI_window_debugger_is_stopped() && Debugger_stopped && !Main_rewinding && !Main_rzx_seeking;
}

bool UI_window_debugger_has_keys(void)
{
    // A step runs without the pause for a moment. The rewind is also a pause, but its key is the one of stepping back
    return is_open && !UI_modal_count && !Main_rewinding && (Main_paused || Debugger_has_order());
}
