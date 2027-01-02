#include "debug_server.h"

#include <stdint.h>
#include <string.h>
#include "app_version.h"
#include "bytes.h"
#include "debugger.h"
#include "local_socket.h"
#include "main.h"
#include "memory.h"
#include "models.h"
#include "platform.h"
#include "rewind.h"
#include "ui_text.h"
#include "ui_window_debugger.h"
#include "ui_window_notification.h"
#include "z80.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define DEFAULT_PORT          14000 // The one of its examples
#define PROGRAM_NAME          "BadZX v" APP_VERSION

// A command is the length of its data (4 bytes), a number that the answer repeats, the command and its data. An answer is its length, with the
// number, the number and its data
#define HEADER_SIZE           6
#define COMMAND_DATA_MAX      0x10100
#define ANSWER_HEADER_SIZE    5
#define ANSWER_DATA_MAX       0x20000
#define NOTIFICATION_SEQUENCE 0
#define START_SECONDS         1 // For the first command. Meanwhile, no other program can connect

#define BANK_SIZE             0x4000
#define RAM_START             0x4000
#define MEMORY_SIZE           0x10000
#define BREAKPOINTS_MAX       1000
#define SLOTS_MAX             4

// The machines that DeZog knows, with the numbers that it gives to their banks: in the 128K, the RAM from 0 and the two ROMs after it. In the
// 16K and the 48K, the ROM and the whole RAM. The Scorpion goes as a 48K, what the CPU sees, as its RAM pages from 8 have no number there
#define MACHINE_16K           1
#define MACHINE_48K           2
#define MACHINE_128K          3
#define BANK_ROM              0
#define BANK_RAM              1
#define BANK_128K_ROM         8
#define BANK_128K_COUNT       10

typedef enum
{
    COMMAND_INIT                   = 1,
    COMMAND_CLOSE                  = 2,
    COMMAND_GET_REGISTERS          = 3,
    COMMAND_CONTINUE               = 6,
    COMMAND_PAUSE                  = 7,
    COMMAND_GET_SUPPORTED_COMMANDS = 24,
    COMMAND_READ_BANK_MEMORY       = 25,
    COMMAND_READ_MEMORY_BLOCKS     = 28,
    COMMAND_ADD_BREAKPOINT         = 40,
    COMMAND_REMOVE_BREAKPOINT      = 41,
    COMMAND_COUNT                  = 42
} Command;

typedef enum
{
    REASON_NONE        = 0, // The end of a step
    REASON_MANUAL      = 1,
    REASON_BREAKPOINT  = 2,
    REASON_READ        = 3,
    REASON_WRITE       = 4,
    REASON_OTHER       = 255
} Reason;

// Returns false to close the connection
typedef bool (*CommandFunction)(const uint8_t* data, size_t length);

typedef struct
{
    bool used;
    uint16_t address;
    bool is_added; // The user didn't have it
} RemoteBreakpoint;

bool Debug_server_connected = false;

static int server_port = -1;
static Local_Socket* listener = NULL;
static Local_Socket* connection = NULL;

static uint8_t input[HEADER_SIZE + COMMAND_DATA_MAX];
static size_t input_length;
static uint8_t output[ANSWER_HEADER_SIZE + ANSWER_DATA_MAX];
static size_t output_length;
static bool has_started; // The first command has come
static int64_t connection_tick;
static bool is_closing;

static bool is_running;   // DeZog waits to know when it stops
static bool is_step;      // Until one of its two addresses
static bool stop_asked;
static RemoteBreakpoint breakpoints[BREAKPOINTS_MAX]; // Their number for DeZog is the index plus 1

#pragma region Answers
static void put(const void* data, size_t length)
{
    memcpy(&output[output_length], data, length);
    output_length += length;
}

static void put8(uint8_t value)
{
    output[output_length++] = value;
}

static void put16(uint16_t value)
{
    bytes_write16(&output[output_length], value);
    output_length += 2;
}

static void start_message(uint8_t sequence)
{
    output_length = ANSWER_HEADER_SIZE - 1;
    put8(sequence);
}

static bool send_message(void)
{
    bytes_write32(output, (uint32_t)(output_length - (ANSWER_HEADER_SIZE - 1)));
    return Local_socket_send(connection, output, output_length);
}
#pragma endregion

#pragma region Memory banks
static uint8_t get_machine(void)
{
    if (Model_current->paging_enabled && Model_current->ram_pages_count <= BANK_128K_ROM)
    {
        return MACHINE_128K;
    }

    return Model_current->id == MODEL_ZX_SPECTRUM_16K_ID ? MACHINE_16K : MACHINE_48K;
}

static int get_slots(uint8_t slots[SLOTS_MAX])
{
    if (get_machine() != MACHINE_128K)
    {
        slots[0] = BANK_ROM;
        slots[1] = BANK_RAM;
        return 2;
    }

    // Of the four ROMs of the +2A and +3, the last one is the BASIC, as the last of the two that DeZog knows
    for (int i = 0; i < SLOTS_MAX; i++)
    {
        const Memory_Page page = Memory_get_page(i);
        slots[i] = (uint8_t)(page.type == MEMORY_PAGE_RAM ? page.number : BANK_128K_ROM + (page.number & 1));
    }
    return SLOTS_MAX;
}

static uint8_t get_bank(uint16_t address)
{
    uint8_t slots[SLOTS_MAX];
    const int count = get_slots(slots);
    return slots[count == SLOTS_MAX ? address / BANK_SIZE : address >= RAM_START ? 1 : 0];
}

static uint8_t read_bank(uint8_t bank, uint16_t offset)
{
    if (get_machine() != MACHINE_128K)
    {
        const int address = bank == BANK_RAM ? RAM_START + offset : offset;
        const int end = bank == BANK_RAM ? MEMORY_SIZE : bank == BANK_ROM ? RAM_START : 0;
        return address < end ? Memory_read((uint16_t)address) : 0xff;
    }

    if (bank >= BANK_128K_COUNT || offset >= BANK_SIZE)
    {
        return 0xff;
    }

    // The 48K BASIC and the one before
    const int first_rom = Model_current->basic_rom_page - 1;
    return bank < BANK_128K_ROM ? Memory_get_ram_page(bank)[offset] : Memory_get_rom_page(first_rom + bank - BANK_128K_ROM)[offset];
}
#pragma endregion

#pragma region Breakpoints
static const RemoteBreakpoint* find_breakpoint(uint16_t address)
{
    for (int i = 0; i < BREAKPOINTS_MAX; i++)
    {
        if (breakpoints[i].used && breakpoints[i].address == address)
        {
            return &breakpoints[i];
        }
    }
    return NULL;
}

static void remove_breakpoint(int index)
{
    RemoteBreakpoint* breakpoint = &breakpoints[index];
    if (!breakpoint->used)
    {
        return;
    }
    breakpoint->used = false;

    // There can be several in an address
    if (find_breakpoint(breakpoint->address) == NULL && breakpoint->is_added && Debugger_has_breakpoint(breakpoint->address))
    {
        Debugger_toggle_breakpoint(breakpoint->address);
    }
}
#pragma endregion

#pragma region Commands
static bool command_init(const uint8_t* data, size_t length)
{
    (void)data;
    (void)length;

    // DeZog starts with the machine stopped
    has_started = true;
    Debugger_stop();
    Main_set_paused(true);
    is_running = false;

    static const uint8_t ANSWER[] = { 0, 2, 2, 0 }; // No error, and the version of the protocol
    put(ANSWER, sizeof(ANSWER));
    put8(get_machine());
    put(PROGRAM_NAME, sizeof(PROGRAM_NAME));
    return true;
}

static bool command_close(const uint8_t* data, size_t length)
{
    (void)data;
    (void)length;

    is_closing = true;
    return true;
}

static bool command_get_registers(const uint8_t* data, size_t length)
{
    (void)data;
    (void)length;

    const Z80_Registers* r = &Z80_registers;
    const uint16_t pairs[] = { r->pc.w, r->sp.w, r->af.w, r->bc.w, r->de.w, r->hl.w, r->ix.w, r->iy.w, r->af_.w, r->bc_.w, r->de_.w, r->hl_.w };
    for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
    {
        put16(pairs[i]);
    }

    put8((uint8_t)((r->r & 0x7f) | (r->r7 & 0x80)));
    put8(r->i);
    put8(r->im);
    put8(0);

    uint8_t slots[SLOTS_MAX];
    const int count = get_slots(slots);
    put8((uint8_t)count);
    put(slots, (size_t)count);
    return true;
}

// DeZog makes its steps with one or two addresses where the next instruction can be
static bool command_continue(const uint8_t* data, size_t length)
{
    if (length < 6)
    {
        return false;
    }

    const bool has_first = data[0] != 0;
    const bool has_second = data[3] != 0;
    const uint16_t first = bytes_read16(&data[1]);
    const uint16_t second = bytes_read16(&data[4]);

    is_running = true;
    is_step = has_first || has_second;
    stop_asked = false;
    if (is_step)
    {
        Debugger_run_to_either(has_first ? first : second, has_second ? second : first);
        Main_run_debugger();
    }
    else
    {
        Main_set_paused(false);
    }
    return true;
}

static bool command_pause(const uint8_t* data, size_t length)
{
    (void)data;
    (void)length;

    if (is_running)
    {
        stop_asked = true;
        Debugger_stop();
        Main_set_paused(true);
    }
    return true;
}

static bool command_read_bank_memory(const uint8_t* data, size_t length)
{
    if (length < 5)
    {
        return false;
    }

    const uint16_t offset = bytes_read16(&data[1]);
    const uint16_t size = bytes_read16(&data[3]);
    for (int i = 0; i < size; i++)
    {
        put8(offset + i < MEMORY_SIZE ? read_bank(data[0], (uint16_t)(offset + i)) : 0xff);
    }
    return true;
}

// After the length of the answer, the address and the size of each block
static bool command_read_memory_blocks(const uint8_t* data, size_t length)
{
    size_t total = 0;
    for (size_t i = 4; i + 4 <= length; i += 4)
    {
        const uint16_t address = bytes_read16(&data[i]);
        const uint16_t size = bytes_read16(&data[i + 2]);
        total += size;
        if (total > ANSWER_DATA_MAX)
        {
            return false;
        }

        for (int j = 0; j < size; j++)
        {
            put8(Memory_read((uint16_t)(address + j)));
        }
    }
    return true;
}

// The bank isn't used: DeZog goes on by itself when it stops in another one, and it also checks the conditions
static bool command_add_breakpoint(const uint8_t* data, size_t length)
{
    if (length < 3)
    {
        return false;
    }

    int index = 0;
    while (index < BREAKPOINTS_MAX && breakpoints[index].used)
    {
        index++;
    }

    const uint16_t address = bytes_read16(data);
    const RemoteBreakpoint* other = find_breakpoint(address);
    const bool is_added = other != NULL ? other->is_added : !Debugger_has_breakpoint(address);
    if (index < BREAKPOINTS_MAX && !Debugger_has_breakpoint(address))
    {
        Debugger_add_breakpoint((Debugger_Breakpoint){ DEBUGGER_BREAKPOINT_EXECUTE, address, false, 0 });
    }

    if (index == BREAKPOINTS_MAX || !Debugger_has_breakpoint(address))
    {
        put16(0); // There is no room for it
        return true;
    }

    breakpoints[index] = (RemoteBreakpoint){ true, address, is_added };
    put16((uint16_t)(index + 1));
    return true;
}

static bool command_remove_breakpoint(const uint8_t* data, size_t length)
{
    if (length < 2)
    {
        return false;
    }

    const int index = bytes_read16(data) - 1;
    if (index >= 0 && index < BREAKPOINTS_MAX)
    {
        remove_breakpoint(index);
    }
    return true;
}

static bool command_get_supported_commands(const uint8_t* data, size_t length);

static const CommandFunction COMMANDS[COMMAND_COUNT] =
{
    [COMMAND_INIT]                   = command_init,
    [COMMAND_CLOSE]                  = command_close,
    [COMMAND_GET_REGISTERS]          = command_get_registers,
    [COMMAND_CONTINUE]               = command_continue,
    [COMMAND_PAUSE]                  = command_pause,
    [COMMAND_GET_SUPPORTED_COMMANDS] = command_get_supported_commands,
    [COMMAND_READ_BANK_MEMORY]       = command_read_bank_memory,
    [COMMAND_READ_MEMORY_BLOCKS]     = command_read_memory_blocks,
    [COMMAND_ADD_BREAKPOINT]         = command_add_breakpoint,
    [COMMAND_REMOVE_BREAKPOINT]      = command_remove_breakpoint
};

// A bit for each one
static bool command_get_supported_commands(const uint8_t* data, size_t length)
{
    (void)data;
    (void)length;

    uint8_t bits[(COMMAND_COUNT + 7) / 8] = { 0 };
    for (int i = 0; i < COMMAND_COUNT; i++)
    {
        bits[i / 8] |= (uint8_t)((COMMANDS[i] != NULL ? 1 : 0) << (i % 8));
    }
    put(bits, sizeof(bits));
    return true;
}
#pragma endregion

#pragma region Connection
static void start_connection(void)
{
    Debug_server_connected = true;
    input_length = 0;
    has_started = false;
    connection_tick = Platform_get_ticks();
    is_closing = false;
    is_running = false;
    memset(breakpoints, 0, sizeof(breakpoints));
}

static void end_connection(void)
{
    Local_socket_close(connection);
    connection = NULL;
    Debug_server_connected = false;

    if (!has_started)
    {
        return;
    }

    for (int i = 0; i < BREAKPOINTS_MAX; i++)
    {
        remove_breakpoint(i);
    }

    // The window of the debugger can go on with what is stopped
    if (!UI_window_debugger_is_open())
    {
        Rewind_forget_steps();
        Debugger_enable_breakpoints(false);
        const bool stopped = Debugger_stopped;
        Debugger_continue();
        if (stopped && !Main_paused_before_debugger)
        {
            Main_set_paused(false);
        }
    }

    UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, UI_TEXT_ICON_LINK " DeZog disconnected.");
}

static bool run_command(uint8_t sequence, uint8_t command, const uint8_t* data, size_t length)
{
    // Anything can connect to the port, as a web page
    if (!has_started && command != COMMAND_INIT)
    {
        return false;
    }

    if (!has_started)
    {
        Debugger_enable_breakpoints(true);
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, UI_TEXT_ICON_LINK " DeZog connected.");
    }

    if (command >= COMMAND_COUNT || COMMANDS[command] == NULL)
    {
        return false; // It knows which ones there are
    }

    start_message(sequence);
    return COMMANDS[command](data, length) && send_message() && !is_closing;
}

// Returns false if the connection has to be closed
static bool read_commands(void)
{
    const int count = Local_socket_receive(connection, &input[input_length], sizeof(input) - input_length);
    if (count < 0)
    {
        return false;
    }
    input_length += (size_t)count;

    size_t start = 0;
    while (input_length - start >= HEADER_SIZE)
    {
        const uint32_t length = bytes_read32(&input[start]);
        if (length > COMMAND_DATA_MAX)
        {
            return false;
        }

        if (input_length - start < HEADER_SIZE + length)
        {
            break;
        }

        if (!run_command(input[start + 4], input[start + 5], &input[start + HEADER_SIZE], length))
        {
            return false;
        }
        start += HEADER_SIZE + length;
    }

    memmove(input, &input[start], input_length - start);
    input_length -= start;
    return true;
}

static bool notify_stop(void)
{
    const Debugger_Breakpoint* breakpoint = Debugger_get_reason();
    uint16_t address = Z80_registers.pc.w;
    Reason reason = is_step && !stop_asked ? REASON_NONE : REASON_MANUAL;
    if (breakpoint != NULL)
    {
        switch (breakpoint->kind)
        {
            case DEBUGGER_BREAKPOINT_EXECUTE: reason = REASON_BREAKPOINT; break;
            case DEBUGGER_BREAKPOINT_READ:    reason = REASON_READ; break;
            case DEBUGGER_BREAKPOINT_WRITE:   reason = REASON_WRITE; break;
            default:                          reason = REASON_OTHER; break;
        }
        address = reason == REASON_READ || reason == REASON_WRITE ? breakpoint->address : address;
    }

    // The ones that the user has in BadZX mean nothing to DeZog, which would go on
    if (reason == REASON_READ || reason == REASON_WRITE || (reason == REASON_BREAKPOINT && find_breakpoint(address) == NULL))
    {
        reason = REASON_OTHER;
    }

    start_message(NOTIFICATION_SEQUENCE);
    put8(1); // A pause
    put8((uint8_t)reason);
    put16(address);
    put8((uint8_t)(get_bank(address) + 1));
    if (reason == REASON_OTHER)
    {
        static const char TEXT[] = "Breakpoint of BadZX.";
        put(TEXT, sizeof(TEXT));
    }
    else
    {
        put8(0);
    }
    return send_message();
}

void Debug_server_set_port(int port)
{
    server_port = port > 0 && port <= 0xffff ? port : DEFAULT_PORT;
}

bool Debug_server_init(void)
{
    if (server_port < 0)
    {
        return true;
    }

    listener = Local_socket_listen(server_port);
    return listener != NULL;
}

void Debug_server_clean_up(void)
{
    Local_socket_close(connection);
    Local_socket_close(listener);
    connection = NULL;
    listener = NULL;
    Debug_server_connected = false;
}

void Debug_server_update(void)
{
    if (listener == NULL)
    {
        return;
    }

    if (connection == NULL)
    {
        connection = Local_socket_accept(listener);
        if (connection == NULL)
        {
            return;
        }
        start_connection();
    }

    bool ok = read_commands() && (has_started || Platform_get_ticks() - connection_tick < (int64_t)PLATFORM_TICKS_PER_SECOND * START_SECONDS);
    if (ok && is_running && Debugger_stopped)
    {
        is_running = false;
        ok = notify_stop();
    }

    if (!ok)
    {
        end_connection();
    }
}
#pragma endregion
