#include "wd_1793.h"

#include <stdlib.h>
#include <string.h>
#include "ula.h"
#include "settings.h"
#include "rzx.h"
#include "rewind.h"
#include "state_parts.h"
#include "str.h"
#include "paths.h"
#include "file.h"
#include "bytes.h"
#include "floppy_sound.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WD_MAX_FILE_SIZE           (16 * 1024 * 1024)

#define SECTOR_SIZE                256
#define TRACK_SIZE                 (16 * SECTOR_SIZE)

// The disk information, in sector 9 of track 0
#define TRD_INFO_OFFSET            0x800
#define TRD_FIRST_FREE_TRACK       (TRD_INFO_OFFSET + 226)
#define TRD_DISK_TYPE              (TRD_INFO_OFFSET + 227)
#define TRD_FREE_SECTORS           (TRD_INFO_OFFSET + 229)
#define TRD_SIGNATURE              (TRD_INFO_OFFSET + 231)
#define TRD_PASSWORD               (TRD_INFO_OFFSET + 234)
#define TRD_PASSWORD_LENGTH        9
#define TRD_LABEL                  (TRD_INFO_OFFSET + 245)
#define TRD_LABEL_LENGTH           8

#define EMPTY_DISK_TYPE            0x16    // 80 tracks, 2 sides
#define EMPTY_DISK_TRACKS          160

#define CATALOG_MAX_FILES          128
#define TRD_ENTRY_LENGTH           16
#define SCL_FILE_COUNT_OFFSET      8
#define SCL_ENTRIES_OFFSET         9
#define SCL_ENTRY_LENGTH           14
#define ENTRY_TYPE_OFFSET          8       // 'B' for a BASIC program
#define ENTRY_END                  0x00    // First byte of the name
#define ENTRY_DELETED              0x01

#define WD_TRACKHEADER             0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xc2, 0xc2, 0xc2, 0xfc, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e

#define WD_SECTORHEADER_PRE        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa1, 0xa1, 0xa1, 0xfe, 0x00, 0x00

#define WD_SECTORHEADER_POST       0x01, 0x00, 0x00, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e

#define WD_SECTORDATA_PRE          0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xa1, 0xa1, 0xa1, 0xfb

#define WD_SECTORDATA              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
                                   0x00, 0x00

#define WD_SECTORDATA_POST         0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e

#define WD_TRACK_POST              0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e, \
                                   0x4e, 0x4e, 0x4e, 0x4e, 0x4e, 0x4e

#define WD_DISK_CONTROL_READ       0x0000
#define WD_DISK_CONTROL_SEEK_UP    0x0100
#define WD_DISK_CONTROL_SEEK_DOWN  0x0300
#define WD_DISK_CONTROL_WRITE      0x0400

#define WD_DISK_OUT_STEPPING       0x40
#define WD_DISK_OUT_TRACK_0        0x80
#define WD_DISK_OUT_INDEX          0x20

#define WD_CLK                     0x01
#define WD_DDEN                    0x02
#define WD_TEST                    0x04

#define WD_RATE_SELECT             (WD_CLK | WD_DDEN | WD_TEST)

#define WD_HLD                     0x000008
#define WD_HLT                     0x000010
#define WD_INTRQ                   0x000020
#define WD_DIRE                    0x000040
#define WD_WRITING                 0x000080
#define WD_DRQ                     0x000100
#define WD_FINTRQ                  0x000400
#define WD_POWER_0                 0x001000
#define WD_POWER_1                 0x002000
#define WD_POWER_2                 0x004000
#define WD_POWER_3                 0x008000
#define WD_NOT_TO_READY            0x010000
#define WD_READY_TO_NOT            0x020000
#define WD_INDEX_PULSE             0x040000
#define WD_IMMEDIATE               0x080000

// Byte-level work of a command, run by WD_tact every WD_STEP_TACTS
typedef enum
{
    WD_STEP_IDLE = 0,
    WD_STEP_WAITING,
    WD_STEP_WAITING_MARK,
    WD_STEP_READ_BYTE,
    WD_STEP_WRITE_BYTE,
    WD_STEP_LAST_WRITE_BYTE,
    WD_STEP_WAIT_INDEX,
    WD_STEP_WRITE_RAW
} StepState;

// Stage of the command being run, advanced by process()
typedef enum
{
    WD_NONE = 0,
    WD_SETTING_HEADER,
    WD_SETTING_END,
    WD_TYPE_I_0,
    WD_TYPE_I_1,
    WD_TYPE_I_CHECK,
    WD_TYPE_I_UPDATE,
    WD_TYPE_I_SEEK,
    WD_TYPE_I_END,
    WD_READ_HEADER,
    WD_TYPE_I_HEADER_READ,
    WD_READ_HEADER_BYTES,
    WD_READ_CRC,
    WD_TYPE_I_HEAD_SET,
    WD_TYPE_II_SET_HEAD,
    WD_TYPE_II_COMMAND,
    WD_READ_DATA_FLAG,
    WD_READ_DATA_FLAG_2,
    WD_READ_DATA,
    WD_READ_SECTOR_HEADER,
    WD_READ_ADDRESS_WAIT,
    WD_READ_ADDRESS_BYTES,
    WD_WRITE_DATA_FLAG,
    WD_WRITE_DATA,
    WD_WRITE_CRC_1,
    WD_WRITE_CRC_2,
    WD_WRITE_END,
    WD_WRITE_LAST,
    WD_READ_ADDRESS_DATA_FLAG,
    WD_WRITE_TRACK,
    WD_WRITE_TRACK_CRC,
    WD_WRITE_TRACK_START,
    WD_READ_TRACK_START,
    WD_READ_TRACK_DATA
} State;

#define WD_STATUS_BUSY             0x01
#define WD_STATUS_INDEX            0x02
#define WD_STATUS_TRACK_0          0x04
#define WD_STATUS_CRC              0x08
#define WD_STATUS_SEEK             0x10
#define WD_STATUS_HEAD_LOADED      0x20
#define WD_STATUS_PROTECTED        0x40
#define WD_STATUS_NOT_READY        0x80

#define WD_STATUS_DATA_REQUEST     0x02
#define WD_STATUS_LOST_DATA        0x04
#define WD_STATUS_RECORD_NOT_FOUND 0x10
#define WD_STATUS_RECORD_TYPE      0x20
#define WD_STATUS_WRITE_FAULT      0x20

#define WD_STATUS_SET_WP           0x0100
#define WD_STATUS_SET_TRACK_0      0x0200
#define WD_STATUS_SET_INDEX        0x0400
#define WD_STATUS_SET_HEAD         0x0800

#define WD_HEAD_BIT                0x08
#define WD_UPDATE_BIT              0x10
#define WD_VERIFY_BIT              0x04
#define WD_STEP_IN_OUT             0x40
#define WD_TYPE_I                  0x80

#define WD_MARK                    0xa1a1a1
#define WD_INDEX_MARK              0xc2
#define WD_SECTOR_MARK             0xa1

#define WD_STEP_TACTS              112
#define WD_IDLE_CATCH_UP_MAX       6700
#define WD_SETTING_HEADER_TIME     3750

static const uint8_t WD_SYSTEM_34_TRACK[] =
{
    WD_TRACKHEADER,
    WD_SECTORHEADER_PRE, 0x01, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x02, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x03, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x04, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x05, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x06, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x07, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x08, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x09, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x0a, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x0b, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x0c, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x0d, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x0e, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x0f, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_SECTORHEADER_PRE, 0x10, WD_SECTORHEADER_POST, WD_SECTORDATA_PRE, WD_SECTORDATA, WD_SECTORDATA_POST,
    WD_TRACK_POST
};

static const uint32_t WD_RATES[8][4] =
{
    {1500, 3000, 5000, 7500},
    { 750, 1500, 2500, 3750},
    {1500, 3000, 5000, 7500},
    { 750, 1500, 2500, 3750},
    {  92,   95,   99,  104},
    {  46,   47,   49,   52},
    {  92,   95,   99,  104},
    {  46,   47,   49,   52}
};

static const uint16_t WD_SECTOR_DATA_POSITION[] = {162, 554, 946, 1338, 1730, 2122, 2514, 2906, 3298, 3690, 4082, 4474, 4866, 5258, 5650, 6042};

int WD_drive;
int WD_led;
uint8_t WD_track;
uint8_t WD_side;
uint8_t WD_sector;
bool WD_enabled = false;
WD_Disk* WD_disks[4];

static State state;
static StepState step_state;
static State next_state;
static uint32_t control;
static uint32_t counter;

static uint8_t command;
static uint8_t track;
static uint8_t sector;
static uint8_t data;
static uint8_t data_seek_register;
static uint16_t status;

static uint8_t header[7];
static uint8_t header_index;

static int selected_disk_index;
static uint8_t previous_disk_index;

static uint8_t retries;

static int skipped_steps;

static uint64_t mark_at_head;
static uint8_t byte_at_head;
static uint8_t byte_to_write;

static int side;

static bool scl_converted;
static uint8_t track_0[2304];

static int write_track_mark;
static int write_track_sector;

static int led_off_count = 0;

// Every variable of the controller, for WD_get_state
static const State_Part STATE_PARTS[] =
{
    STATE_PART(state),
    STATE_PART(step_state),
    STATE_PART(next_state),
    STATE_PART(control),
    STATE_PART(counter),
    STATE_PART(command),
    STATE_PART(track),
    STATE_PART(sector),
    STATE_PART(data),
    STATE_PART(data_seek_register),
    STATE_PART(status),
    STATE_PART(header),
    STATE_PART(header_index),
    STATE_PART(selected_disk_index),
    STATE_PART(previous_disk_index),
    STATE_PART(retries),
    STATE_PART(skipped_steps),
    STATE_PART(mark_at_head),
    STATE_PART(byte_at_head),
    STATE_PART(byte_to_write),
    STATE_PART(side),
    STATE_PART(scl_converted),
    STATE_PART(track_0),
    STATE_PART(write_track_mark),
    STATE_PART(write_track_sector),
    STATE_PART(led_off_count),
    STATE_PART(WD_drive),
    STATE_PART(WD_led),
    STATE_PART(WD_track),
    STATE_PART(WD_side),
    STATE_PART(WD_sector)
};

#define STATE_PART_COUNT ((int)(sizeof(STATE_PARTS) / sizeof(STATE_PARTS[0])))

#pragma region Disk data and images
static void led_on(int value)
{
    WD_drive = selected_disk_index;
    WD_led = value;
    if (track <= WD_disks[selected_disk_index]->track_count)
    {
        WD_track = track;
    }
    WD_side = (uint8_t)side;
    WD_sector = sector;
    led_off_count = 40000;
}

static void read_disk_data(WD_Disk* disk, uint8_t* buffer, int count)
{
    while (count--)
    {
        *buffer++ = (disk->data_index < disk->data_length) ? disk->data[disk->data_index] : 0;
        disk->data_index++;
    }
}

// While a recording plays nothing is written: it would change the disk that is inserted now, and again each time the playback goes back
static bool is_write_protected(const WD_Disk* disk)
{
    return disk->write_protect || Rzx_playing || Rewind_previewing;
}

static void write_disk_data(WD_Disk* disk, const uint8_t* buffer, int count)
{
    while (count--)
    {
        // The command can have started before going back
        if (disk->data_index < disk->data_size && !Rewind_previewing)
        {
            disk->data[disk->data_index] = *buffer;
            disk->modified = true;
            Rewind_clear();

            if (disk->data_index >= disk->data_length)
            {
                disk->data_length = (disk->data_index / SECTOR_SIZE + 1) * SECTOR_SIZE;
            }
        }

        disk->data_index++;
        buffer++;
    }
}

static void scl_to_trd(WD_Disk* disk, uint8_t* trd_track_0)
{
    uint8_t number_of_files;

    memset(trd_track_0, 0, 2304);

    disk->data_index = 8;
    read_disk_data(disk, &number_of_files, 1);

    const int entries = number_of_files > 128 ? 128 : number_of_files;

    char disk_name_array[9] = "SCL_DISK";

    int start_sector = 0;
    int start_track = 1;

    uint8_t value;
    for (int i = 0; i < entries; i++)
    {
        int n = i << 4;

        for (int j = 0; j < 13; j++)
        {
            read_disk_data(disk, &value, 1);
            trd_track_0[n + j] = value;
        }

        read_disk_data(disk, &value, 1);
        trd_track_0[n + 13] = value;
        trd_track_0[n + 14] = (uint8_t)start_sector;
        trd_track_0[n + 15] = (uint8_t)start_track;

        int new_start_track = (start_track * 16 + start_sector + value) / 16;
        start_sector = (start_track * 16 + start_sector + value) - 16 * new_start_track;
        start_track = new_start_track;
    }

    trd_track_0[2273] = (uint8_t)start_sector;
    trd_track_0[2274] = (uint8_t)start_track;
    trd_track_0[2275] = 22;
    trd_track_0[2276] = (uint8_t)entries;
    const int free_count = 2560 - (start_track << 4) - start_sector;
    bytes_write16(trd_track_0 + 2277, (uint32_t)(free_count > 0 ? free_count : 0));
    trd_track_0[2279] = 0x10;

    for (int i = 0; i < 9; i++)
    {
        trd_track_0[2282 + i] = 0x20;
    }

    for (int i = 0; i < 8; i++)
    {
        trd_track_0[2293 + i] = disk_name_array[i];
    }

    disk->scl_data_offset = (9 + (number_of_files * 14)) - 4096;
}
#pragma endregion

#pragma region Steps of the disk under the head
static void disk_step_read(void)
{
    WD_Disk* disk = WD_disks[selected_disk_index];

    if (disk == NULL)
    {
        return;
    }

    disk->byte_at_head = 0;

    disk->signal = disk->track_index ? 0 : WD_DISK_OUT_TRACK_0;

    if (disk->index_delay)
    {
        disk->index_delay--;
        disk->signal |= WD_DISK_OUT_INDEX;
        return;
    }

    if (disk->sector_buffer_index < 0xff)
    {
        disk->sector_buffer_index++;
        disk->index++;
        disk->byte_at_head = disk->sector_buffer[disk->sector_buffer_index];
        return;
    }

    if (disk->index != 0xffffffff && disk->index >= /*6417*/ 6663)
    {
        disk->index = 0xffffffff;
        disk->sector_buffer_index = 0xff;
        disk->index_delay = 25;
        return;
    }

    disk->index++;

    const uint32_t current_sector = (disk->index - 146) / 392;

    if (current_sector < 16)
    {
        if (disk->index == WD_SECTOR_DATA_POSITION[current_sector])
        {
            disk->byte_at_head = (!disk->track_index && side) ? (uint8_t)disk->track_0_side_1_data : (uint8_t)disk->track_index;
            return;
        }

        if (disk->index == (uint32_t)WD_SECTOR_DATA_POSITION[current_sector] + 1)
        {
            // Side byte of the ID field
            disk->byte_at_head = (uint8_t)side;
            return;
        }

        if (disk->index == (uint32_t)(WD_SECTOR_DATA_POSITION[current_sector] + 44))
        {
            if ((disk->scl) && (!disk->track_index) && (!side))
            {
                if (!scl_converted)
                {
                    scl_to_trd(disk, track_0);
                    scl_converted = true;
                }

                if (current_sector < 9)
                {
                    memcpy(disk->sector_buffer, track_0 + (current_sector << 8), 0x100);
                }
                else
                {
                    memset(disk->sector_buffer, 0, 0x100);
                }
            }
            else
            {
                const int seek_pointer = (disk->track_index << (11 + disk->side_count)) + (side << 12) + (current_sector << 8) + disk->scl_data_offset;

                disk->data_index = seek_pointer;
                read_disk_data(disk, disk->sector_buffer, 0x100);
            }

            disk->byte_at_head = disk->sector_buffer[0];
            disk->sector_buffer_index = 0;

            return;
        }
    }

    disk->byte_at_head = WD_SYSTEM_34_TRACK[disk->index];
}

static void disk_step_write(uint8_t byte)
{
    WD_Disk* disk = WD_disks[selected_disk_index];

    if (disk == NULL)
    {
        return;
    }

    disk->byte_at_head = 0;

    disk->signal = disk->track_index ? 0 : WD_DISK_OUT_TRACK_0;

    if (disk->index_delay)
    {
        disk->index_delay--;
        disk->signal |= WD_DISK_OUT_INDEX;
        return;
    }

    if (disk->sector_buffer_index < 0xff)
    {
        disk->sector_buffer_index++;

        disk->sector_buffer[disk->sector_buffer_index] = byte;

        if (disk->sector_buffer_index == 0xff)
        {
            disk->data_index -= 0x100;
            write_disk_data(disk, disk->sector_buffer, 0x100);
        }

        disk->index++;

        return;
    }

    if (disk->index != 0xffffffff && disk->index >= 6663)
    {
        disk->index = 0xffffffff;
        disk->sector_buffer_index = 0xff;
        disk->index_delay = 25;
        return;
    }

    disk->index++;

    const uint32_t current_sector = (disk->index - 146) / 392;

    if (current_sector < 16)
    {
        if (disk->index == (uint32_t)(WD_SECTOR_DATA_POSITION[current_sector] + 44))
        {
            const int seek_pointer = (disk->track_index << (11 + disk->side_count)) + (side << 12) + (current_sector << 8);

            disk->data_index = seek_pointer;
            read_disk_data(disk, disk->sector_buffer, 0x100);

            disk->sector_buffer[0] = byte;

            disk->sector_buffer_index = 0;
        }
    }
}
#pragma endregion

#pragma region Commands of the head (type I)
// Stops the current command without an interrupt, as Force Interrupt does.
static void stop_command(void)
{
    status &= ~WD_STATUS_BUSY;
    state = WD_NONE;
    step_state = WD_STEP_IDLE;
    control &= ~(WD_WRITING | WD_DRQ);
    retries = 15;
}

static void end_process(void)
{
    stop_command();
    control |= WD_INTRQ;
}

static void process(void);

// Starts a command that moves the head: Restore, Seek or a step
static void start_type_i(void)
{
    if (command & WD_STEP_IN_OUT)
    {
        if (command & 0x20)
        {
            control &= ~WD_DIRE;
        }
        else
        {
            control |= WD_DIRE;
        }

        if (command & WD_UPDATE_BIT)
        {
            state = WD_TYPE_I_UPDATE;
        }
        else
        {
            state = WD_TYPE_I_SEEK;
        }
    }
    else
    {
        if (command & 0x20)
        {
            if (command & WD_UPDATE_BIT)
            {
                state = WD_TYPE_I_UPDATE;
            }
            else
            {
                state = WD_TYPE_I_SEEK;
            }
        }
        else
        {
            if (!(command & 0x10))
            {
                track = 0xff;
                data = 0;
            }

            data_seek_register = data;
            state = WD_TYPE_I_CHECK;
        }
    }

    process();
}

// Ends the seek if the head is at its track, otherwise chooses the direction of the next step
static void check_seek_target(void)
{
    if (track == data_seek_register)
    {
        state = WD_TYPE_I_END;
    }
    else
    {
        if (data_seek_register > track)
        {
            control |= WD_DIRE;
        }
        else
        {
            control &= ~WD_DIRE;
        }
        state = WD_TYPE_I_UPDATE;
    }
    process();
}

static void step_head(void)
{
    if (!(control & WD_DIRE) && (WD_disks[selected_disk_index]->signal & WD_DISK_OUT_TRACK_0))
    {
        track = 0;
        state = WD_TYPE_I_END;
        process();
    }
    else
    {
        if (control & WD_DIRE)
        {
            if (WD_disks[selected_disk_index]->track_index < WD_disks[selected_disk_index]->track_count)
            {
                WD_disks[selected_disk_index]->track_index++;
                Floppy_sound_step();
            }
        }
        else
        {
            if (WD_disks[selected_disk_index]->track_index > 0)
            {
                WD_disks[selected_disk_index]->track_index--;
                Floppy_sound_step();
            }
        }

        disk_step_read();

        led_on(1);

        counter = (WD_RATES[(control & WD_RATE_SELECT) ^ 0x4][command & 0x3]) >> 3;

        step_state = WD_STEP_WAITING;
        if (!(command & 0xe0))
        {
            state = WD_TYPE_I_CHECK;
        }
        else
        {
            state = WD_TYPE_I_END;
        }
    }
}

// The head has arrived: checks the track with a sector header if the command asks for it
static void end_type_i(void)
{
    if (command & WD_VERIFY_BIT)
    {
        if (control & WD_HLD)
        {
            next_state = WD_TYPE_I_HEAD_SET;
            state = WD_SETTING_HEADER;
        }
        else
        {
            retries = 5;
            state = WD_READ_HEADER;
            next_state = WD_TYPE_I_HEADER_READ;
        }

        process();
    }
    else
    {
        status |= WD_STATUS_SET_HEAD;
        end_process();
    }
}
#pragma endregion

#pragma region Commands of sectors and tracks (types II and III)
// Read Address: gives the bytes of a sector header to the CPU
static void read_address_byte(void)
{
    if (!retries)
    {
        status |= WD_STATUS_SEEK;
        end_process();
        return;
    }

    led_on(1);

    if (header_index == 0xff)
    {
        if (byte_at_head != 0xfe)
        {
            state = WD_READ_ADDRESS_WAIT;
            process();
            return;
        }
    }
    else
    {
        if (header_index < 7)
        {
            header[header_index] = byte_at_head;
        }

        data = byte_at_head;

        if (control & WD_DRQ)
        {
            status |= WD_STATUS_LOST_DATA;
        }
        control |= WD_DRQ;
    }

    header_index++;

    if (header_index == 0x6)
    {
        sector = header[0];
        end_process();
    }
}

// Stores a sector header, then goes on with next_state
static void read_header_byte(void)
{
    if (!retries)
    {
        status |= WD_STATUS_SEEK;
        end_process();
        return;
    }

    if (header_index != 0xff)
    {
        if (header_index < 7)
        {
            header[header_index] = byte_at_head;
        }
    }

    header_index++;

    if (header_index == 0x7)
    {
        state = next_state;
        process();
        return;
    }

    step_state = WD_STEP_READ_BYTE;
}

static void verify_track(void)
{
    if (!retries)
    {
        status |= WD_STATUS_SEEK;
        end_process();
        return;
    }

    if (header[0] != 0xfe)
    {
        state = WD_READ_HEADER;
        process();
        return;
    }

    if (header[1] != track)
    {
        state = WD_READ_HEADER;
        process();
        return;
    }

    status &= ~WD_STATUS_CRC;
    end_process();
}

// Starts Read Sector, Write Sector, Read Address, Write Track or Read Track
static void start_type_ii_iii(void)
{
    if ((command & 0xc0) == 0x80)
    {
        if (command & 0x20)
        {
            if (is_write_protected(WD_disks[selected_disk_index]))
            {
                status |= WD_STATUS_PROTECTED;
                end_process();
                return;
            }
        }

        retries = 5;
        step_state = WD_STEP_WAITING_MARK;
        mark_at_head = WD_MARK;

        header_index = 0xff;
        state = WD_READ_HEADER_BYTES;
        next_state = WD_READ_SECTOR_HEADER;
    }
    else if ((command & 0xf0) == 0xc0)
    {
        retries = 5;
        state = WD_READ_ADDRESS_WAIT;
        process();
    }
    else if ((command & 0xf0) == 0xf0)
    {
        if (is_write_protected(WD_disks[selected_disk_index]))
        {
            status |= WD_STATUS_PROTECTED;
            end_process();
            return;
        }

        state = WD_WRITE_TRACK_START;
        step_state = WD_STEP_WAIT_INDEX;
        control |= WD_DRQ;
        write_track_mark = 0;
    }
    else if ((command & 0xf0) == 0xe0)
    {
        state = WD_READ_TRACK_START;
        step_state = WD_STEP_WAIT_INDEX;
    }
}

// Looks for the sector of the command: goes on to its data, or to the next header
static void check_sector_header(void)
{
    if (header[0] != 0xfe)
    {
        state = WD_READ_HEADER;
        process();
        return;
    }

    if (header[1] != track)
    {
        state = WD_READ_HEADER;
        process();
        return;
    }

    if (header[3] != sector)
    {
        state = WD_READ_HEADER;
        process();
        return;
    }

    if ((command & 0x2) && (header[2] != ((command >> 3) & 0x1)))
    {
        state = WD_READ_HEADER;
        process();
        return;
    }

    status &= ~WD_STATUS_CRC;

    counter = 0x100;

    step_state = WD_STEP_WAITING_MARK;
    mark_at_head = WD_MARK;

    if (command & 0x20)
    {
        state = WD_WRITE_DATA_FLAG;
        control |= WD_DRQ;
    }
    else
    {
        state = WD_READ_DATA_FLAG;
    }
}

static void write_data_byte(void)
{
    if (control & WD_DRQ)
    {
        if (WD_disks[selected_disk_index]->sector_buffer_index < 0xff)
        {
            WD_disks[selected_disk_index]->data_index -= 0x100;
            write_disk_data(WD_disks[selected_disk_index], WD_disks[selected_disk_index]->sector_buffer, WD_disks[selected_disk_index]->sector_buffer_index);
        }

        status |= WD_STATUS_LOST_DATA;
        control &= ~WD_WRITING;
        end_process();
        return;
    }

    led_on(2);

    byte_at_head = data;
    data = 0;

    if (--counter)
    {
        control |= WD_DRQ;
    }
    else
    {
        state = WD_WRITE_CRC_1;
    }
}

static void check_data_mark(void)
{
    if (byte_at_head == 0xf8)
    {
        status |= WD_STATUS_RECORD_TYPE;
    }
    else if (byte_at_head == 0xfb)
    {
        status &= ~WD_STATUS_RECORD_TYPE;
    }
    else
    {
        state = WD_READ_HEADER;
        process();
        return;
    }
    state = WD_READ_DATA;
}

static void read_data_byte(void)
{
    led_on(1);

    data = byte_at_head;

    if (control & WD_DRQ)
    {
        status |= WD_STATUS_LOST_DATA;
    }

    control |= WD_DRQ;
    if (!--counter)
    {
        state = WD_READ_CRC;
        counter = 2;
    }
}

// After the CRC, goes on with the next sector or ends the command
static void read_data_crc(void)
{
    if (!--counter)
    {
        status &= ~WD_STATUS_CRC;

        if (command & 0x10)
        {
            sector++;
            state = WD_TYPE_II_COMMAND;
            process();
        }
        else
        {
            end_process();
        }
    }
}

static void start_write_track(void)
{
    if (control & WD_DRQ)
    {
        status |= WD_STATUS_LOST_DATA;
        end_process();
        return;
    }

    control |= WD_WRITING;
    state = WD_WRITE_TRACK;

    WD_disks[selected_disk_index]->index = 0xffffffff;
    WD_disks[selected_disk_index]->sector_buffer_index = 0xff;
    WD_disks[selected_disk_index]->index_delay = 0;

    process();
}

static void write_track_byte(void)
{
    if (!retries)
    {
        end_process();
        return;
    }

    if (control & WD_DRQ)
    {
        if (WD_disks[selected_disk_index]->sector_buffer_index < 0xff)
        {
            WD_disks[selected_disk_index]->data_index -= 0x100;
            write_disk_data(WD_disks[selected_disk_index], WD_disks[selected_disk_index]->sector_buffer, WD_disks[selected_disk_index]->sector_buffer_index);
        }

        status |= WD_STATUS_LOST_DATA;
        control &= ~WD_WRITING;
        end_process();
        return;
    }

    led_on(2);

    switch (data)
    {
        case 0xf5:
        {
            write_track_mark++;

            byte_at_head = WD_SECTOR_MARK;
            step_state = WD_STEP_WRITE_BYTE;
            control |= WD_DRQ;
            break;
        }

        case 0xf7:
        {
            write_track_mark = 0;

            byte_at_head = 0;
            step_state = WD_STEP_WRITE_BYTE;
            state = WD_WRITE_TRACK_CRC;
            break;
        }

        default:
        {
            if (write_track_mark == 3 && data == 0xfe)
            {
                write_track_mark = 0b100000000;
            }
            else if (write_track_mark == 3 && data == 0xfb)
            {
                if (write_track_sector >= 1 && write_track_sector <= 16)
                {
                    WD_disks[selected_disk_index]->index = WD_SECTOR_DATA_POSITION[write_track_sector - 1] + 41;
                }
            }
            else if (write_track_mark & 0b100000000)
            {
                write_track_mark++;
                if (write_track_mark == 0b100000001)
                {
                    if (track == 0 && side == 1)
                    {
                        WD_disks[selected_disk_index]->track_0_side_1_data = data;
                    }
                }
                else
                {
                    if (write_track_mark == 0b100000011)
                    {
                        write_track_sector = data;
                        write_track_mark = 0;
                    }
                }
            }
            else
            {
                write_track_mark = 0;
            }

            byte_at_head = data;
            step_state = WD_STEP_WRITE_BYTE;
            control |= WD_DRQ;
            break;
        }
    }
}
#pragma endregion

#pragma region State machine
// Runs the current stage of the command
static void process(void)
{
    if (state != WD_NONE && WD_disks[selected_disk_index] == NULL)
    {
        status |= WD_STATUS_NOT_READY;
        end_process();
        return;
    }

    switch (state)
    {
        case WD_SETTING_HEADER:
        {
            if (control & WD_HLD)
            {
                state = next_state;
                process();
                return;
            }

            led_on(1);

            control |= WD_HLD;
            counter = 1;
            state = WD_SETTING_END;
            step_state = WD_STEP_WAITING;
            return;
        }

        case WD_SETTING_END:
        {
            control |= WD_HLT;
            state = next_state;
            process();
            return;
        }

        case WD_TYPE_I_0:
        {
            if (command & WD_HEAD_BIT)
            {
                next_state = WD_TYPE_I_1;
                state = WD_SETTING_HEADER;
            }
            else
            {
                control &= ~(WD_HLD | WD_HLT);
                state = WD_TYPE_I_1;
            }
            process();
            return;
        }

        case WD_TYPE_I_1:
        {
            start_type_i();
            return;
        }

        case WD_TYPE_I_CHECK:
        {
            check_seek_target();
            return;
        }

        case WD_TYPE_I_UPDATE:
        {
            if (control & WD_DIRE)
            {
                track++;
            }
            else
            {
                track--;
            }

            state = WD_TYPE_I_SEEK;
            process();
            return;
        }

        case WD_TYPE_I_SEEK:
        {
            step_head();
            return;
        }

        case WD_TYPE_I_END:
        {
            end_type_i();
            return;
        }

        case WD_TYPE_I_HEAD_SET:
        {
            retries = 5;
            state = WD_READ_HEADER;
            next_state = WD_TYPE_I_HEADER_READ;
            process();
            return;
        }

        case WD_READ_HEADER:
        {
            if (!retries)
            {
                status |= WD_STATUS_SEEK;
                end_process();
                return;
            }

            step_state = WD_STEP_WAITING_MARK;
            mark_at_head = WD_MARK;

            header_index = 0xff;
            state = WD_READ_HEADER_BYTES;
            return;
        }

        case WD_READ_ADDRESS_WAIT:
        {
            if (!retries)
            {
                status |= WD_STATUS_SEEK;
                end_process();
                return;
            }

            step_state = WD_STEP_WAITING_MARK;
            mark_at_head = WD_MARK;

            header_index = 0xff;
            state = WD_READ_ADDRESS_DATA_FLAG;
            return;
        }

        case WD_READ_ADDRESS_DATA_FLAG:
        {
            step_state = WD_STEP_READ_BYTE;
            state = WD_READ_ADDRESS_BYTES;
            return;
        }

        case WD_READ_ADDRESS_BYTES:
        {
            read_address_byte();
            return;
        }

        case WD_READ_HEADER_BYTES:
        {
            read_header_byte();
            return;
        }

        case WD_TYPE_I_HEADER_READ:
        {
            verify_track();
            return;
        }

        case WD_TYPE_II_SET_HEAD:
        {
            next_state = WD_TYPE_II_COMMAND;
            state = WD_SETTING_HEADER;
            process();
            return;
        }

        case WD_TYPE_II_COMMAND:
        {
            start_type_ii_iii();
            return;
        }

        case WD_READ_SECTOR_HEADER:
        {
            check_sector_header();
            return;
        }

        case WD_READ_DATA_FLAG:
        {
            step_state = WD_STEP_READ_BYTE;
            state = WD_READ_DATA_FLAG_2;
            return;
        }

        case WD_WRITE_DATA_FLAG:
        {
            step_state = WD_STEP_WRITE_BYTE;
            state = WD_WRITE_DATA;
            control |= WD_WRITING;
            byte_at_head = (command & 0x1) ? 0xf8 : 0xfb;
            return;
        }

        case WD_WRITE_DATA:
        {
            write_data_byte();
            return;
        }

        case WD_WRITE_CRC_1:
        {
            state = WD_WRITE_CRC_2;
            return;
        }

        case WD_WRITE_CRC_2:
        {
            state = WD_WRITE_LAST;
            return;
        }

        case WD_WRITE_LAST:
        {
            state = WD_WRITE_END;
            step_state = WD_STEP_LAST_WRITE_BYTE;
            return;
        }

        case WD_WRITE_END:
        {
            control &= ~WD_WRITING;

            if (command & 0x10)
            {
                sector++;
                state = WD_TYPE_II_COMMAND;
                process();
            }
            else
            {
                end_process();
            }
            return;
        }

        case WD_READ_DATA_FLAG_2:
        {
            check_data_mark();
            return;
        }

        case WD_READ_DATA:
        {
            read_data_byte();
            return;
        }

        case WD_READ_CRC:
        {
            read_data_crc();
            return;
        }

        case WD_WRITE_TRACK_START:
        {
            start_write_track();
            return;
        }

        case WD_WRITE_TRACK:
        {
            write_track_byte();
            return;
        }

        case WD_WRITE_TRACK_CRC:
        {
            byte_at_head = 0x0;
            step_state = WD_STEP_WRITE_BYTE;
            state = WD_WRITE_TRACK;
            control |= WD_DRQ;
            return;
        }

        case WD_READ_TRACK_START:
        {
            step_state = WD_STEP_READ_BYTE;
            state = WD_READ_TRACK_DATA;
            retries = 1;
            return;
        }

        case WD_READ_TRACK_DATA:
        {
            if (!retries)
            {
                end_process();
                return;
            }

            led_on(1);

            if (control & WD_DRQ)
            {
                status |= WD_STATUS_LOST_DATA;
            }

            control |= WD_DRQ;
            data = byte_at_head;
            return;
        }
    }
}

static void catch_up_idle_steps(void)
{
    uint32_t steps = skipped_steps;
    skipped_steps = 0;

    if (steps == 0 || WD_disks[selected_disk_index] == NULL ||
        step_state != WD_STEP_IDLE || (control & (WD_HLD | WD_HLT)) != 0)
    {
        return;
    }

    while (steps--)
    {
        disk_step_read();
    }

    previous_disk_index = WD_disks[selected_disk_index]->signal;
}

static void count_revolution(uint8_t disk_index, uint8_t signal)
{
    if (retries && (disk_index & WD_DISK_OUT_INDEX) && (signal & WD_DISK_OUT_INDEX))
    {
        if (!--retries)
        {
            process();
        }
    }
}

static void write_step(uint8_t disk_index, uint8_t signal)
{
    count_revolution(disk_index, signal);

    byte_to_write = byte_at_head;
    process();
}
#pragma endregion

#pragma region Ports, clock and state
void WD_io_write(uint16_t port, uint8_t value)
{
    switch (port & 0x00ff)
    {
        case 0x1f:

            if ((value & 0xf0) == 0xd0)
            {
                if (status & WD_STATUS_BUSY)
                {
                    stop_command();
                }
                else
                {
                    status = WD_STATUS_SET_INDEX | WD_STATUS_SET_TRACK_0 | WD_STATUS_SET_WP;
                }

                if ((value & 0xf) == 0x0)
                {
                    control &= ~(WD_INTRQ | WD_FINTRQ);
                }
                else
                {
                    if (value & 0x8)
                    {
                        control |= WD_FINTRQ;
                    }
                    else
                    {
                        control = (control & 0xffff) | ((value & 0xf) << 16); // Set conditions
                    }
                }

                return;
            }

            if (!(status & WD_STATUS_BUSY))
            {
                control &= ~(WD_INTRQ | WD_FINTRQ);

                command = value;

                if (WD_disks[selected_disk_index] && (control & (WD_POWER_0 << selected_disk_index)))
                {
                    if (command & WD_TYPE_I)
                    {
                        if ((command & 0xc0) == 0x80 || (command & 0xfb) == 0xc0 || (command & 0xfb) == 0xf0 || (command & 0xfb) == 0xe0)
                        {
                            state = WD_TYPE_II_SET_HEAD;
                            status = WD_STATUS_BUSY;

                            if (command & WD_VERIFY_BIT)
                            {
                                step_state = WD_STEP_WAITING;
                                counter = 937;
                            }
                            else
                            {
                                process();
                            }
                        }
                        else
                        {
                            control |= WD_INTRQ;
                        }
                    }
                    else
                    {
                        status = WD_STATUS_SET_INDEX | WD_STATUS_SET_TRACK_0 | WD_STATUS_SET_WP | WD_STATUS_BUSY;
                        state = WD_TYPE_I_0;
                        process();
                    }
                }
                else
                {
                    status = WD_STATUS_NOT_READY;
                    control |= WD_INTRQ;
                }
            }

            break;

        case 0x3f:
            track = value;
            break;

        case 0x5f:
            sector = value;
            break;

        case 0x7f:
            data = value;
            control &= ~WD_DRQ;
            break;

        case 0x00ff:
            if (!(value & 0x4))
            {
                WD_reset();
            }

            if (selected_disk_index != (value & 0x3))
            {
                selected_disk_index = value & 0x3;
                if (WD_disks[selected_disk_index] != NULL && side && WD_disks[selected_disk_index]->side_count == 1)
                {
                    side = 0;
                }
                scl_converted = false;
            }

            if (value & 0x8)
            {
                control |= WD_TEST;
            }
            else
            {
                control &= ~WD_TEST;
            }

            if (value & 0x10)
            {
                side = 0;
            }
            else
            {
                if (WD_disks[selected_disk_index] != NULL)
                {
                    side = WD_disks[selected_disk_index]->side_count == 1 ? 0 : 1;
                }
                else
                {
                    side = 1;
                }
            }

            if (value & 0x40)
            {
                control |= WD_DDEN;
            }
            else
            {
                control &= ~WD_DDEN;
            }

            break;
    }
}

uint8_t WD_io_read(uint16_t port)
{
    uint8_t r;

    switch (port & 0x00ff)
    {
        case 0x1f:
            control &= ~WD_INTRQ;

            catch_up_idle_steps();

            r = (uint8_t)(status & 0xff);

            if (WD_disks[selected_disk_index])
            {
                if (status & WD_STATUS_SET_WP)
                {
                    if (is_write_protected(WD_disks[selected_disk_index]))
                    {
                        r |= WD_STATUS_PROTECTED;
                    }
                    else
                    {
                        r &= ~WD_STATUS_PROTECTED;
                    }
                }

                if ((status & WD_STATUS_SET_TRACK_0) && (WD_disks[selected_disk_index]->signal & WD_DISK_OUT_TRACK_0))
                {
                    r |= WD_STATUS_TRACK_0;
                }

                if ((status & WD_STATUS_SET_INDEX) && (WD_disks[selected_disk_index]->signal & WD_DISK_OUT_INDEX))
                {
                    r |= WD_STATUS_INDEX;
                }
                else
                {
                    if (control & WD_DRQ)
                    {
                        r |= WD_STATUS_DATA_REQUEST;
                    }
                }

                if (status & WD_STATUS_SET_HEAD)
                {
                    r |= WD_STATUS_HEAD_LOADED;
                }
            }
            else
            {
                r |= WD_STATUS_NOT_READY;
            }

            return r;

        case 0x3f:
            return track;

        case 0x5f:
            return sector;

        case 0x7f:
            control &= ~WD_DRQ;
            return data;

        case 0x00ff:
        {
            uint8_t v = 0;
            if (control & WD_DRQ)
            {
                v |= 0x40;
            }
            if (control & (WD_INTRQ | WD_FINTRQ))
            {
                v |= 0x80;
            }
            return v;
        }
    }

    return 0;
}

void WD_tact(void)
{
    if (ULA_tacts % WD_STEP_TACTS)
    {
        return;
    }

    if (step_state == WD_STEP_IDLE && (control & (WD_HLD | WD_HLT)) == 0)
    {
        if (skipped_steps < WD_IDLE_CATCH_UP_MAX)
        {
            skipped_steps++;
        }

        return;
    }

    skipped_steps = 0;

    uint8_t disk_mark = 0x00;
    uint8_t signal = 0x00;

    if (WD_disks[selected_disk_index])
    {
        if ((control & WD_WRITING) && !is_write_protected(WD_disks[selected_disk_index]))
        {
            disk_step_write(byte_to_write);
            disk_mark = 0;
        }
        else
        {
            disk_step_read();
            disk_mark = WD_disks[selected_disk_index]->byte_at_head;
        }

        signal = WD_disks[selected_disk_index]->signal;
    }

    uint8_t disk_index = signal ^ previous_disk_index;
    previous_disk_index = signal;

    switch (step_state)
    {
        case WD_STEP_IDLE:
        {
            if (retries && (disk_index & WD_DISK_OUT_INDEX) && (signal & WD_DISK_OUT_INDEX))
            {
                if (!--retries)
                {
                    control &= ~(WD_HLD | WD_HLT);
                    return;
                }
            }

            if (led_off_count)
            {
                led_off_count--;
            }
            else
            {
                WD_led = 0;
            }
            break;
        }

        case WD_STEP_WAITING:
        {
            if (!--counter)
            {
                process();
            }

            break;
        }

        case WD_STEP_WAITING_MARK:
        {
            count_revolution(disk_index, signal);

            if ((mark_at_head & 0xff) == disk_mark)
            {
                mark_at_head >>= 8;
                if (!mark_at_head)
                {
                    process();

                    if (control & WD_WRITING)
                    {
                        write_step(disk_index, signal);
                    }
                }
            }
            else
            {
                mark_at_head = WD_MARK;
            }

            break;
        }

        case WD_STEP_READ_BYTE:
        {
            count_revolution(disk_index, signal);

            byte_at_head = disk_mark;
            process();
            byte_at_head = 0;

            break;
        }

        case WD_STEP_WRITE_BYTE:
        case WD_STEP_WRITE_RAW:
            write_step(disk_index, signal);
            break;

        case WD_STEP_LAST_WRITE_BYTE:
            process();
            break;

        case WD_STEP_WAIT_INDEX:
        {
            if ((disk_index & WD_DISK_OUT_INDEX) && (signal & WD_DISK_OUT_INDEX))
            {
                retries = 1;
                process();
            }
            break;
        }
    }
}

// The controller has no motor signal: the disk spins while the head is loaded or a command is running
bool WD_is_motor_on(void)
{
    return WD_enabled && WD_disks[selected_disk_index] != NULL && ((control & WD_HLD) || (status & WD_STATUS_BUSY));
}

void WD_reset(void)
{
    for (int i = 0; i < 4; i++)
    {
        WD_led = 0;
        WD_track = 0;
    }

    WD_enabled = Settings_current.devices.beta_disk;
    state = WD_NONE;
    step_state = WD_STEP_IDLE;
    next_state = WD_NONE;
    counter = 0;
    control &= 0xf000;
    command = sector = data = data_seek_register = 0x0;
    status = WD_STATUS_SET_INDEX | WD_STATUS_SET_TRACK_0 | WD_STATUS_SET_WP;
    track = 0xff;
    write_track_mark = 0;
    header_index = 0;
    retries = 0;
    skipped_steps = 0;
    side = 0;
    selected_disk_index = 0;
    scl_converted = false;
}

void* WD_get_state(void)
{
    const size_t size = State_parts_size(STATE_PARTS, STATE_PART_COUNT);
    WD_Disk* saved = WD_enabled ? calloc(1, sizeof(WD_Disk) * 4 + size) : NULL;
    if (saved == NULL)
    {
        return NULL;
    }

    for (int i = 0; i < 4; i++)
    {
        if (WD_disks[i] != NULL)
        {
            saved[i] = *WD_disks[i];
        }
    }

    State_parts_get(STATE_PARTS, STATE_PART_COUNT, (uint8_t*)(saved + 4));
    return saved;
}

void WD_set_state(const void* saved)
{
    if (saved == NULL || !WD_enabled)
    {
        return;
    }

    const WD_Disk* disks = saved;
    for (int i = 0; i < 4; i++)
    {
        WD_Disk* disk = WD_disks[i];
        if (disk == NULL)
        {
            continue;
        }

        // Not its file nor if it was saved
        disk->byte_at_head = disks[i].byte_at_head;
        disk->signal = disks[i].signal;
        disk->track_index = disks[i].track_index;
        disk->index = disks[i].index;
        disk->index_delay = disks[i].index_delay;
        memcpy(disk->sector_buffer, disks[i].sector_buffer, sizeof(disk->sector_buffer));
        disk->sector_buffer_index = disks[i].sector_buffer_index;
        disk->data_index = disks[i].data_index;
        disk->scl_data_offset = disks[i].scl_data_offset;
        disk->track_0_side_1_data = disks[i].track_0_side_1_data;
    }

    State_parts_set(STATE_PARTS, STATE_PART_COUNT, (const uint8_t*)(disks + 4));
}

void WD_clean_up(void)
{
    for (int i = 0; i < 4; i++)
    {
        if (WD_disks[i] != NULL)
        {
            free(WD_disks[i]->path);
            free(WD_disks[i]->data);
            free(WD_disks[i]);
            WD_disks[i] = NULL;
        }
    }
}
#pragma endregion

#pragma region Inserting, saving and ejecting disks
// The disk keeps the buffer, or it's freed if it isn't a right image. The path can be NULL
static bool insert_image(int unit, uint8_t* buffer, size_t length, const char* path)
{
    WD_Disk* disk = calloc(1, sizeof(WD_Disk));
    if (disk == NULL)
    {
        free(buffer);
        return false;
    }

    disk->data = buffer;
    disk->data_length = (int)length;
    disk->data_size = (int)length;
    disk->path = path != NULL ? string_copy(path) : NULL;

    uint8_t disk_type;

    static const uint8_t signature[8] = { 'S', 'I', 'N', 'C', 'L', 'A', 'I', 'R' };

    if (disk->data_length >= (int)sizeof(signature) && memcmp(disk->data, signature, sizeof(signature)) == 0)
    {
        if (disk->data_length < 9 || disk->data[8] > 128 || disk->data_length < 9 + disk->data[8] * 14)
        {
            goto fail;
        }

        disk->scl = true;
        disk->write_protect = true;
        disk_type = 0x16;
    }
    else
    {
        if (disk->data_length <= 2048 + 227)
        {
            goto fail;
        }

        disk->scl = false;
        disk->write_protect = false;
        disk->scl_data_offset = 0;
        disk_type = disk->data[2048 + 227];
    }

    switch (disk_type)
    {
        case 0x16:
            disk->track_count = 79;
            disk->side_count = 2;
            break;
        case 0x17:
            disk->track_count = 39;
            disk->side_count = 2;
            break;
        case 0x18:
            disk->track_count = 79;
            disk->side_count = 1;
            break;
        case 0x19:
            disk->track_count = 39;
            disk->side_count = 1;
            break;
        default:
            goto fail;
    }

    if (!disk->scl)
    {
        const uint32_t bytes_per_track = (uint32_t)disk->side_count * 16 * 256;
        const uint32_t tracks_needed = (disk->data_length + bytes_per_track - 1) / bytes_per_track;

        if (tracks_needed > (uint32_t)disk->track_count + 1 && tracks_needed <= 83)
        {
            disk->track_count = (uint16_t)(tracks_needed - 1);
        }

        const int full_size = (int)((disk->track_count + 1) * bytes_per_track);
        if (full_size > disk->data_size)
        {
            uint8_t* full_data = realloc(disk->data, full_size);
            if (full_data == NULL)
            {
                goto fail;
            }

            memset(full_data + disk->data_size, 0, full_size - disk->data_size);
            disk->data = full_data;
            disk->data_size = full_size;
        }
    }

    disk->data_index = 0;

    disk->track_0_side_1_data = 0;
    disk->sector_buffer_index = 0xff;

    WD_disks[unit] = disk;
    Rewind_clear();

    control |= WD_POWER_0 << unit;

    return true;

fail:
    free(disk->path);
    free(disk->data);
    free(disk);
    return false;
}

bool WD_insert_disk(int unit, const char* file_name)
{
    if (unit >= 4)
    {
        return false;
    }

    WD_eject_disk(unit);

    uint8_t* buffer;
    size_t length;
    if (File_read(file_name, WD_MAX_FILE_SIZE, &buffer, &length) != FILE_READ_OK)
    {
        return false;
    }

    return insert_image(unit, buffer, length, file_name);
}

bool WD_insert_empty_disk(int unit)
{
    if (unit >= 4)
    {
        return false;
    }

    WD_eject_disk(unit);

    const size_t length = EMPTY_DISK_TRACKS * TRACK_SIZE;
    uint8_t* image = calloc(length, 1);
    if (image == NULL)
    {
        return false;
    }

    // As FORMAT leaves it: only the track of the catalog is used
    image[TRD_FIRST_FREE_TRACK] = 1;
    image[TRD_DISK_TYPE] = EMPTY_DISK_TYPE;
    bytes_write16(image + TRD_FREE_SECTORS, (EMPTY_DISK_TRACKS - 1) * TRACK_SIZE / SECTOR_SIZE);
    image[TRD_SIGNATURE] = 0x10;
    memset(image + TRD_PASSWORD, ' ', TRD_PASSWORD_LENGTH);
    memset(image + TRD_LABEL, ' ', TRD_LABEL_LENGTH);

    return insert_image(unit, image, length, NULL);
}

// A disk with the layout of two sides that was formatted with one: its file has only the tracks of side 0, one after the other
static bool write_side_0(const char* path, const WD_Disk* disk)
{
    uint8_t* image = malloc(disk->data_length);
    if (image == NULL)
    {
        return false;
    }

    int length = 0;
    for (int offset = 0; offset < disk->data_length; offset += 2 * TRACK_SIZE)
    {
        const int count = min(TRACK_SIZE, disk->data_length - offset);
        memcpy(image + length, disk->data + offset, count);
        length += count;
    }

    const bool written = File_write(path, image, length) == FILE_WRITE_OK;
    free(image);
    return written;
}

static bool write_image(const char* path, const WD_Disk* disk)
{
    const uint8_t disk_type = disk->data[TRD_DISK_TYPE];
    if (disk->side_count == 2 && (disk_type == 0x18 || disk_type == 0x19))
    {
        return write_side_0(path, disk);
    }

    return File_write(path, disk->data, disk->data_length) == FILE_WRITE_OK;
}

bool WD_save_disk(int unit, const char* file_name)
{
    WD_Disk* disk = unit < 4 ? WD_disks[unit] : NULL;
    if (disk == NULL || disk->scl)
    {
        return false;
    }

    // file_name can be the path of the disk
    char* path = string_copy(file_name);
    if (path == NULL || !write_image(path, disk))
    {
        free(path);
        return false;
    }

    free(disk->path);
    disk->path = path;
    disk->modified = false;
    return true;
}

void WD_eject_disk(int unit)
{
    if (WD_disks[unit] != NULL)
    {
        free(WD_disks[unit]->path);
        free(WD_disks[unit]->data);
        free(WD_disks[unit]);
        WD_disks[unit] = NULL;
        Rewind_clear();

        if (selected_disk_index == unit)
        {
            end_process();

            side = 0;

            scl_converted = false;
        }

        control &= ~(WD_POWER_0 << unit);
    }
}

// The BASIC program to run from a disk: "boot", or the last one of the catalog without it. Returns false if there are none
bool WD_get_boot_file(int unit, uint8_t name[WD_FILE_NAME_LENGTH])
{
    const WD_Disk* disk = WD_disks[unit];
    const uint8_t* entry = disk->data;
    int entry_length = TRD_ENTRY_LENGTH;
    int count = CATALOG_MAX_FILES;
    bool found = false;

    if (disk->scl)
    {
        entry += SCL_ENTRIES_OFFSET;
        entry_length = SCL_ENTRY_LENGTH;
        count = disk->data[SCL_FILE_COUNT_OFFSET];
    }

    for (int i = 0; i < count && entry[0] != ENTRY_END; i++, entry += entry_length)
    {
        if (entry[0] == ENTRY_DELETED || entry[ENTRY_TYPE_OFFSET] != 'B')
        {
            continue;
        }

        memcpy(name, entry, WD_FILE_NAME_LENGTH);
        found = true;

        if (memcmp(name, "boot    ", WD_FILE_NAME_LENGTH) == 0)
        {
            break;
        }
    }

    return found;
}
#pragma endregion
