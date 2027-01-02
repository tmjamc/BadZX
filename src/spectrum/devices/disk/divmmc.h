#ifndef DIVMMC_H
#define DIVMMC_H

#include <stdint.h>
#include <stdbool.h>
#include "models.h"

// The DivMMC of Mario Prato, with its first version of the logic: 8K of ROM and 128K of RAM that take the place of the ROM of the Spectrum, and an
// SD card. The ROM is usually the one of esxDOS, which BadZX can't include: the user has to choose the file. The programming model is the one
// of the DivIDE (https://github.com/mprato/DivMMC)

#define DIVMMC_ROM_SIZE 0x2000

typedef enum
{
    DIVMMC_OK,
    DIVMMC_ERR_ROM_READ,
    DIVMMC_ERR_ROM_SIZE,
    DIVMMC_ERR_CARD // It works, but without a card
} DivMMC_Result;

typedef struct DivMMC_State DivMMC_State;

extern bool DivMMC_connected;
extern DivMMC_Result DivMMC_load_result; // Of the last DivMMC_load

// Reads the ROM and opens the card of the settings. It has to be followed by a reset
DivMMC_Result DivMMC_load(void);
void DivMMC_clean_up(void);

void DivMMC_reset(void); // As when it gets power
void DivMMC_machine_replaced(void); // The Spectrum has other memory, maybe of another model. Its own RAM stays, but not over the ROM

bool DivMMC_is_for_model(const Model_Info* model); // Turned on, and the model hasn't a Beta disk, which uses the same addresses

bool DivMMC_is_port(uint16_t port);
uint8_t DivMMC_io_read(uint16_t port);
void DivMMC_io_write(uint16_t port, uint8_t data);

// Around the fetch of each instruction, as it pages itself when some addresses are executed
bool DivMMC_before_fetch(uint16_t pc); // Returns false if the CPU has taken the NMI instead: a step of its own, as the interrupts
void DivMMC_after_fetch(uint16_t pc);

bool DivMMC_has_started(void); // Its ROM has had the control since the last reset. Until then it does nothing
void DivMMC_press_nmi_button(void);

bool DivMMC_is_nmi_waiting(void); // The button was pressed, and the CPU hasn't taken it yet. The state below doesn't have it
DivMMC_State* DivMMC_get_state(void); // To free with free(). NULL if it isn't connected, or without memory
void DivMMC_set_state(const DivMMC_State* state); // NULL: as DivMMC_machine_replaced

#endif
