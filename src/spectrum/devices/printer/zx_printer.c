#include "zx_printer.h"

#include <stdlib.h>
#include <string.h>
#include "array.h"
#include "settings.h"
#include "ula.h"
#include "rewind.h"
#include "rzx.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PORT_MASK         0x00ff
#define PORT              0x00fb // The real one only looks at A2, but other devices have theirs there

#define CONTROL_SLOW      0x02
#define CONTROL_MOTOR_OFF 0x04
#define CONTROL_STYLUS    0x80

#define STATUS_ENCODER    0x01
#define STATUS_CONTACT    0x80
#define STATUS_UNUSED     0x3e // The bit 6 is 0 when the printer is there

// Sinclair gave 50 characters per second: 80 ms for each row. The distance between the styli isn't documented, so the part of the time outside
// the paper is an estimate, and so is the slow speed, half of the other one
#define PASS_DOTS         384 // From a stylus to the next one
#define PAPER_DOTS        267 // With the margin of 4 mm at the right
#define DOT_TACTS         730
#define DOT_PROGRESS      (DOT_TACTS * 2)
#define FAST_PROGRESS     2
#define SLOW_PROGRESS     1

uint32_t ZX_printer_version = 0;

static ZX_Printer_State printer = { .position = PAPER_DOTS, .control = CONTROL_MOTOR_OFF };
static int64_t last_tacts = 0;
static uint8_t (*rows)[ZX_PRINTER_ROW_BYTES] = NULL;
static size_t row_capacity = 0;
static int row_count = 0;

// A playback and the pictures of the rewind move the printer, but they would print the same again
static bool is_printing(void)
{
    return !Rzx_playing && !Rewind_previewing;
}

static bool feed_paper(void)
{
    if (!is_printing())
    {
        return true;
    }

    if (row_count >= ZX_PRINTER_ROWS_MAX)
    {
        return false;
    }

    void* new_rows = array_reserve(rows, &row_capacity, (size_t)row_count + 1, sizeof(*rows));
    if (new_rows == NULL)
    {
        return false;
    }

    rows = new_rows;
    memset(rows[row_count++], 0, sizeof(*rows));
    ZX_printer_version++;
    return true;
}

static void burn_dot(void)
{
    if (!printer.on_paper || printer.position >= ZX_PRINTER_WIDTH || !is_printing())
    {
        return;
    }

    // The paper can be cut in the middle of a row
    if (row_count == 0 && !feed_paper())
    {
        return;
    }

    rows[row_count - 1][printer.position / 8] |= (uint8_t)(0x80 >> (printer.position % 8));
    ZX_printer_version++;
}

static void move_to_next_dot(void)
{
    if (printer.control & CONTROL_STYLUS)
    {
        burn_dot();
    }

    printer.position = (printer.position + 1) % PASS_DOTS;
    if (printer.position == 0)
    {
        printer.on_paper = feed_paper();
        printer.contact = printer.on_paper;
    }

    if (printer.on_paper && printer.position < PAPER_DOTS)
    {
        printer.encoder = true;
    }
}

void ZX_printer_update(void)
{
    const int64_t tacts = max(ULA_tacts - last_tacts, 0);
    last_tacts = ULA_tacts;

    if (printer.control & CONTROL_MOTOR_OFF)
    {
        return;
    }

    int64_t progress = printer.progress + tacts * ((printer.control & CONTROL_SLOW) ? SLOW_PROGRESS : FAST_PROGRESS);
    for (; progress >= DOT_PROGRESS; progress -= DOT_PROGRESS)
    {
        move_to_next_dot();
    }
    printer.progress = (int)progress;
}

void ZX_printer_sync_clock(void)
{
    last_tacts = ULA_tacts;
}

void ZX_printer_reset(void)
{
    printer.control = CONTROL_MOTOR_OFF;
    printer.contact = false;
    printer.encoder = false;
    ZX_printer_sync_clock();
}

void ZX_printer_clean_up(void)
{
    free(rows);
    rows = NULL;
    row_capacity = 0;
    row_count = 0;
}

bool ZX_printer_is_port(uint16_t addr)
{
    return Settings_current.devices.zx_printer && (addr & PORT_MASK) == PORT;
}

uint8_t ZX_printer_io_read(void)
{
    ZX_printer_update();
    return (uint8_t)(STATUS_UNUSED | (printer.encoder ? STATUS_ENCODER : 0) | (printer.contact ? STATUS_CONTACT : 0));
}

// Both signals wait for the program, until it writes
void ZX_printer_io_write(uint8_t data)
{
    ZX_printer_update();

    printer.control = data;
    printer.contact = false;
    printer.encoder = false;

    // At once, as the ROM turns the stylus off just after the last dot of a row, when it's still on it
    if ((data & CONTROL_STYLUS) && !(data & CONTROL_MOTOR_OFF))
    {
        burn_dot();
    }
}

void ZX_printer_get_state(ZX_Printer_State* state)
{
    ZX_printer_update();
    *state = printer;
}

void ZX_printer_set_state(const ZX_Printer_State* state)
{
    printer = *state;
    ZX_printer_sync_clock();
}

int ZX_printer_get_row_count(void)
{
    return row_count;
}

const uint8_t* ZX_printer_get_row(int row)
{
    return rows[row];
}

void ZX_printer_cut_paper(void)
{
    ZX_printer_clean_up();
    ZX_printer_version++;
}
