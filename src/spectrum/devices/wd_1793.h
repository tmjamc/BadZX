#ifndef WD_1793_H
#define WD_1793_H

#include <stdint.h>
#include <stdbool.h>

#define WD_FILE_NAME_LENGTH 8

typedef struct
{
    char* file_name;
    uint16_t track_count;
    uint8_t side_count;
    uint8_t byte_at_head;
    uint8_t signal;
    uint32_t track_index;
    uint32_t index;
    uint32_t index_delay;
    bool write_protect;
    uint8_t sector_buffer[0x100];
    uint16_t sector_buffer_index;
    uint8_t* data;
    int data_length;
    int data_index;
    bool scl;
    int scl_data_offset;
    int track_0_side_1_data;
} WD_Disk;

extern int WD_drive;
extern int WD_led;
extern uint8_t WD_track;
extern uint8_t WD_side;
extern uint8_t WD_sector;
extern bool WD_enabled;
extern WD_Disk* WD_disks[4];

void WD_io_write(uint16_t port, uint8_t value);
uint8_t WD_io_read(uint16_t port);
void WD_tact(void);
bool WD_is_motor_on(void);
void WD_reset(void);
void WD_clean_up(void);
bool WD_insert_disk(int unit, const char* file_name);
void WD_eject_disk(int unit);
bool WD_get_boot_file(int unit, uint8_t name[WD_FILE_NAME_LENGTH]);

#endif
