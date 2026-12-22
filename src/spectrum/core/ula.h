#ifndef ULA_H
#define ULA_H

#include <stdint.h>
#include <stdbool.h>

#define ULA_FRAME_BORDER 48
#define ULA_FRAME_WIDTH  (ULA_FRAME_BORDER + 256 + ULA_FRAME_BORDER)
#define ULA_FRAME_HEIGHT (ULA_FRAME_BORDER + 192 + ULA_FRAME_BORDER)
#define ULA_FRAME_SIZE   (ULA_FRAME_WIDTH * ULA_FRAME_HEIGHT)

#define ULAPLUS_PORT_REGISTER 0xbf3b
#define ULAPLUS_PORT_DATA     0xff3b

extern uint32_t* ULA_frame;
extern int ULA_current_tact;
extern int64_t ULA_tacts;
extern int ULA_current_frame;
extern uint8_t ULA_port_data;
extern bool ULA_ulaplus_enabled;
extern int64_t ULA_border_snow_tact;
extern uint8_t ULA_border_snow_data;

void ULA_init(void);
void ULA_clean_up(void);
void ULA_tact(void);
void ULA_memory_tacts(uint16_t addr, int tacts);
void ULA_internal_tacts(uint16_t addr, int tacts);
void ULA_memory_access_tacts(uint16_t addr, int tacts);
void ULA_m1_t4_tact(uint16_t addr);
void ULA_io_pre_tacts(uint16_t addr);
void ULA_io_post_tacts(uint16_t addr);
uint8_t ULA_io_read(uint16_t addr);
int ULA_get_uncontended_tacts(int position);
int ULA_get_cycle_tacts(int position, uint16_t addr, int tacts, bool mreq);
int ULA_get_io_read_tacts(int position, uint16_t addr);
uint8_t ULA_read_bus(void);
void ULA_port_write(uint8_t data);
void ULA_set_current_tact(int tact);
void ULA_ulaplus_register_write(uint8_t value);
void ULA_ulaplus_data_write(uint8_t value);
uint8_t ULA_ulaplus_data_read(void);
void ULA_set_keyboard_rows(const uint8_t* rows);
void ULA_update_render_skipping(bool throttle);

#endif
