#ifndef WD_1793_H
#define WD_1793_H

#include <stdint.h>
#include <stdbool.h>

#define WD_FILE_NAME_LENGTH 8

#define BETA_DISK_PORT_MASK   0x00ff
#define BETA_DISK_PORT_STATUS 0x001f // The commands when written
#define BETA_DISK_PORT_TRACK  0x003f
#define BETA_DISK_PORT_SECTOR 0x005f
#define BETA_DISK_PORT_DATA   0x007f
#define BETA_DISK_PORT_SYSTEM 0x00ff

typedef struct
{
    char* path; // Of its file, which can be inside a zip. NULL if it has none yet
    bool modified; // Something was written since it was inserted or saved
    uint16_t last_track; // 79 or 39, and more in a bigger image
    uint8_t side_count;
    uint8_t byte_at_head; // In this step
    uint8_t signal; // WD_DISK_OUT_*
    uint32_t track_index; // Where the head is
    uint32_t index; // Byte of the track under the head
    uint32_t index_delay; // Steps left of the index pulse
    bool write_protect;
    uint8_t sector_buffer[0x100];
    uint16_t sector_buffer_index; // 0xff when the head isn't over the data of a sector
    uint8_t* data;
    int data_length;
    int data_size; // Of the buffer: a .trd can end after the last used sector, and grows when the rest is written
    int data_index; // Next byte to read or write in data
    bool scl;
    int scl_data_offset; // From a position in a .trd to the same one in the .scl
    int track_0_side_1_data; // Track number in the IDs of track 0, side 1, which the format can change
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
// The state of the controller and where the disks are, not what they have: only for the disks that were inserted then. NULL if it's off or
// without memory, and setting NULL does nothing. To be freed with free()
void* WD_get_state(void);
void WD_set_state(const void* saved);
void WD_clean_up(void);
bool WD_insert_disk(int unit, const char* file_name);
bool WD_insert_empty_disk(int unit); // Formatted, without a file
bool WD_save_disk(int unit, const char* file_name); // As .trd. It's the file of the disk from then on
void WD_eject_disk(int unit);
bool WD_get_boot_file(int unit, uint8_t name[WD_FILE_NAME_LENGTH]);

#endif
