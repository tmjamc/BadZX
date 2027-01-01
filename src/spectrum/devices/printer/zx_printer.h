#ifndef ZX_PRINTER_H
#define ZX_PRINTER_H

#include <stdint.h>
#include <stdbool.h>

// The ZX Printer: two styli on a belt burn the aluminium of a black paper, one row of dots at each pass. The program follows the belt with the
// port: it sends each dot when the encoder asks for it. Setting: Settings_current.devices.zx_printer

#define ZX_PRINTER_WIDTH     256
#define ZX_PRINTER_ROW_BYTES (ZX_PRINTER_WIDTH / 8)
#define ZX_PRINTER_ROWS_MAX  55600 // A roll of 20 metres

// Without the paper, which isn't undone
typedef struct
{
    int position; // Of the stylus, in dots from the first one. After the paper, the way to the next one
    int progress; // Inside the dot
    uint8_t control;
    bool contact;
    bool encoder;
    bool on_paper;
} ZX_Printer_State;

extern uint32_t ZX_printer_version; // Changes with the paper

void ZX_printer_reset(void); // Stops the motor. The paper stays
void ZX_printer_clean_up(void);
bool ZX_printer_is_port(uint16_t addr); // Only if it's connected
uint8_t ZX_printer_io_read(void);
void ZX_printer_io_write(uint8_t data);
void ZX_printer_update(void); // Moves it up to now
void ZX_printer_sync_clock(void); // After changing ULA_tacts
void ZX_printer_get_state(ZX_Printer_State* state);
void ZX_printer_set_state(const ZX_Printer_State* state);
int ZX_printer_get_row_count(void);
const uint8_t* ZX_printer_get_row(int row); // The first dot is the bit 7. Until the paper changes
void ZX_printer_cut_paper(void); // And puts a new roll

#endif
