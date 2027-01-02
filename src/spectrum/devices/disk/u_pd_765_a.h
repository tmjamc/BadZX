#ifndef U_PD_765_A_H
#define U_PD_765_A_H

#include <stdint.h>
#include <stdbool.h>

#define UPD_MAX_TRACKS   85
#define UPD_MAX_SIDES    2
#define UPD_MAX_SECTORS  29

#define PLUS3_DOS_PORT_MASK   0xf002
#define PLUS3_DOS_PORT_MOTOR  0x1000 // The port 1ffd, also of the paging
#define PLUS3_DOS_PORT_STATUS 0x2000
#define PLUS3_DOS_PORT_DATA   0x3000

typedef struct
{
    uint8_t c, h, r, n; // Its ID, with the names of the datasheet: cylinder, head, record (its number) and size, 128 << n bytes
    uint8_t st1, st2;   // What the controller answers when reading it
    uint16_t size;
    uint32_t data_length; // In the file, where it can be shorter than the sector, or have several copies of it
    uint8_t copies;
    uint8_t copy_index;
    uint8_t* data;
} UPD_Sector;

typedef struct
{
    uint8_t sector_count;
    uint8_t sector_size_n;
    uint8_t gap3;
    uint8_t filler;
    bool layout_valid;
    uint32_t length;
    uint32_t id_end[UPD_MAX_SECTORS];
    uint32_t data_start[UPD_MAX_SECTORS];
    UPD_Sector sectors[UPD_MAX_SECTORS];
} UPD_Track;

typedef struct
{
    char* path; // Of its file, which can be inside a zip. NULL if it has none yet
    uint8_t track_count;
    uint8_t side_count;
    bool write_protect;
    bool modified; // Something was written since it was inserted or saved
    bool extended;
    bool has_weak_sectors; // With several copies, read one after the other
    UPD_Track tracks[UPD_MAX_TRACKS][UPD_MAX_SIDES];
} UPD_Disk;

extern int UPD_drive;
extern int UPD_led;
extern uint8_t UPD_track;
extern uint8_t UPD_side;
extern uint8_t UPD_sector;

extern bool UPD_motor;
extern bool UPD_speedlock_hack;
extern UPD_Disk* UPD_disks[4];

void UPD_set_motor(bool on);
void UPD_tact(void);
void UPD_reset(void);
// As WD_get_state and WD_set_state. NULL if the model isn't the +3
void* UPD_get_state(void);
void UPD_set_state(const void* saved);
void UPD_clean_up(void);
bool UPD_insert_disk(int unit, const char* file_name);
bool UPD_insert_empty_disk(int unit); // Formatted, without a file
void UPD_eject_disk(int unit);
bool UPD_save_disk(int unit, const char* file_name); // It's the file of the disk from then on
uint8_t UPD_io_read(uint16_t port);
void UPD_io_write(uint16_t port, uint8_t value);

#endif
