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
#define SECTORS_PER_TRACK          16
#define TRACK_SIZE                 (SECTORS_PER_TRACK * SECTOR_SIZE)
#define TRACKS_MAX                 83

// The disk information, in sector 9 of track 0
#define TRD_INFO_OFFSET            0x800
#define TRD_FIRST_FREE_SECTOR      (TRD_INFO_OFFSET + 225)
#define TRD_FIRST_FREE_TRACK       (TRD_INFO_OFFSET + 226)
#define TRD_DISK_TYPE              (TRD_INFO_OFFSET + 227)
#define TRD_FILE_COUNT             (TRD_INFO_OFFSET + 228)
#define TRD_FREE_SECTORS           (TRD_INFO_OFFSET + 229)
#define TRD_SIGNATURE              (TRD_INFO_OFFSET + 231)
#define TRD_SIGNATURE_VALUE        0x10
#define TRD_PASSWORD               (TRD_INFO_OFFSET + 234)
#define TRD_PASSWORD_LENGTH        9
#define TRD_LABEL                  (TRD_INFO_OFFSET + 245)
#define TRD_LABEL_LENGTH           8

#define TRD_TYPE_80_TRACKS_2_SIDES 0x16
#define TRD_TYPE_40_TRACKS_2_SIDES 0x17
#define TRD_TYPE_80_TRACKS_1_SIDE  0x18
#define TRD_TYPE_40_TRACKS_1_SIDE  0x19

#define EMPTY_DISK_TRACKS          160     // Of the two sides

#define CATALOG_MAX_FILES          128
#define CATALOG_SECTORS            9       // With the one of the disk information
#define TRD_ENTRY_LENGTH           16
#define SCL_FILE_COUNT_OFFSET      8
#define SCL_ENTRIES_OFFSET         9
#define SCL_ENTRY_LENGTH           14
#define ENTRY_TYPE_OFFSET          8       // 'B' for a BASIC program
#define ENTRY_LENGTH_IN_SECTORS    13      // The last byte of an entry of a .scl
#define ENTRY_FIRST_SECTOR         14
#define ENTRY_FIRST_TRACK          15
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

// The positions in a track, as WD_SYSTEM_34_TRACK has it
#define TRACK_LAST_INDEX           6663
#define INDEX_BEFORE_TRACK         0xffffffff // The next one is 0
#define FIRST_SECTOR_INDEX         146
#define SECTOR_LAYOUT_LENGTH       392     // Of a sector with its ID and its gaps
#define ID_TO_DATA                 44      // From the track number of the ID to the first byte of the data
#define INDEX_PULSE_STEPS          25
#define SECTOR_BUFFER_LAST         (SECTOR_SIZE - 1) // Also when no sector is under the head

// What is stored of an ID
#define HEADER_MARK                0
#define HEADER_TRACK               1
#define HEADER_SIDE                2
#define HEADER_SECTOR              3
#define HEADER_LENGTH              7
#define HEADER_NOT_STARTED         0xff    // The next one is 0

#define ID_MARK                    0xfe
#define DATA_MARK                  0xfb
#define DELETED_DATA_MARK          0xf8

// What the program sends to format a track: these bytes write a mark and the CRC
#define FORMAT_SECTOR_MARK         0xf5
#define FORMAT_CRC                 0xf7
#define FORMAT_MARK_COUNT          3       // Before an ID or the data
#define FORMAT_IN_ID               0x100   // In write_track_mark, plus the bytes of the ID that have come

#define WD_LED_TIME                40000
#define WD_SEARCH_REVOLUTIONS      5       // Without finding the sector
#define WD_IDLE_REVOLUTIONS        15      // Until the head is unloaded
#define WD_HEAD_SETTLE_STEPS       937     // 30 ms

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

#define WD_HLD                     0x000008    // Head load: the controller asks for it
#define WD_HLT                     0x000010    // The head is loaded
#define WD_INTRQ                   0x000020    // The command has ended
#define WD_DIRECTION_IN            0x000040    // The head moves towards the higher tracks
#define WD_WRITING                 0x000080
#define WD_DRQ                     0x000100    // The CPU has to read or write a byte
#define WD_FORCED_INTRQ            0x000400    // Asked with Force Interrupt
#define WD_POWER_0                 0x001000
#define WD_POWER_1                 0x002000
#define WD_POWER_2                 0x004000
#define WD_POWER_3                 0x008000
#define WD_NOT_TO_READY            0x010000
#define WD_READY_TO_NOT            0x020000
#define WD_INDEX_PULSE             0x040000
#define WD_IMMEDIATE               0x080000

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
#define WD_NOT_TYPE_I              0x80
#define WD_SEEK_BIT                0x10    // Seek, not Restore
#define WD_STEP_BIT                0x20    // Step, without changing the direction
#define WD_STEP_OUT_BIT            0x20    // With WD_STEP_IN_OUT
#define WD_WRITE_SECTOR_BIT        0x20    // Write Sector, not Read Sector
#define WD_MULTIPLE_BIT            0x10
#define WD_COMPARE_SIDE_BIT        0x02
#define WD_DELETED_BIT             0x01

#define WD_COMMAND_MASK            0xf0
#define WD_COMMAND_READ_ADDRESS    0xc0
#define WD_COMMAND_FORCE_INTERRUPT 0xd0
#define WD_COMMAND_READ_TRACK      0xe0
#define WD_COMMAND_WRITE_TRACK     0xf0
#define WD_COMMAND_SECTOR_MASK     0xc0    // Read Sector and Write Sector
#define WD_COMMAND_SECTOR          0x80

// The port of the interface
#define SYSTEM_DRIVE_MASK          0x03
#define SYSTEM_NO_RESET            0x04
#define SYSTEM_TEST                0x08
#define SYSTEM_SIDE_0              0x10
#define SYSTEM_DOUBLE_DENSITY      0x40
#define SYSTEM_READ_DRQ            0x40
#define SYSTEM_READ_INTRQ          0x80

#define WD_MARK                    0xa1a1a1
#define WD_INDEX_MARK              0xc2
#define WD_SECTOR_MARK             0xa1

#define WD_STEP_TACTS              112
#define WD_IDLE_CATCH_UP_MAX       6700
#define WD_HEAD_LOAD_TIME          3750

#define STATE_PART_COUNT ((int)(sizeof(STATE_PARTS) / sizeof(STATE_PARTS[0])))

// Byte-level work of a command, run by WD_tact every WD_STEP_TACTS
typedef enum
{
    WD_STEP_IDLE = 0,
    WD_STEP_WAITING,         // Until counter ends
    WD_STEP_WAITING_MARK,    // Until the bytes of mark_at_head have passed
    WD_STEP_READ_BYTE,
    WD_STEP_WRITE_BYTE,
    WD_STEP_LAST_WRITE_BYTE, // The one before it is still being written
    WD_STEP_WAIT_INDEX,      // Until the track starts
    WD_STEP_WRITE_RAW        // Not used: the same as WD_STEP_WRITE_BYTE
} StepState;

// Stage of the command being run, advanced by process(). The commands of type I move the head, the ones of type II read or write
// sectors, and the ones of type III, a header or a whole track
typedef enum
{
    WD_NONE = 0,
    WD_LOAD_HEAD,           // Loads the head if it isn't, then goes on with next_state
    WD_HEAD_LOADED,
    WD_TYPE_I_SET_HEAD,     // Loads or unloads the head, as the command says
    WD_TYPE_I_COMMAND,      // Chooses the first stage of the command
    WD_TYPE_I_CHECK,        // Is the head at its track?
    WD_TYPE_I_UPDATE,       // Changes the track register
    WD_TYPE_I_SEEK,         // Moves the head one track
    WD_TYPE_I_END,          // The head has arrived
    WD_FIND_HEADER,         // Waits for the next sector header, then goes on with WD_READ_HEADER_BYTES
    WD_TYPE_I_VERIFY_TRACK, // Compares the track of the header with the register
    WD_READ_HEADER_BYTES,   // Stores the header, then goes on with next_state
    WD_READ_CRC,            // Of the data, then the next sector or the end
    WD_TYPE_I_VERIFY,       // Looks for a header, to verify the track
    WD_TYPE_II_SET_HEAD,    // Loads the head. Also for the commands of type III
    WD_TYPE_II_COMMAND,     // Chooses the first stage of the command, or looks for the next sector. Also type III
    WD_READ_DATA_MARK,      // The three 0xa1 have passed: reads the byte after them
    WD_CHECK_DATA_MARK,     // Is it the one of normal or deleted data?
    WD_READ_DATA,
    WD_CHECK_SECTOR_HEADER, // Is it the sector of the command?
    WD_READ_ADDRESS_FIND,   // Waits for the next sector header
    WD_READ_ADDRESS_BYTES,  // Gives its bytes to the CPU
    WD_WRITE_DATA_MARK,     // Starts writing, with the mark of the data
    WD_WRITE_DATA,
    WD_WRITE_CRC_1,         // Only the time of both bytes of the CRC
    WD_WRITE_CRC_2,
    WD_WRITE_END,           // The next sector, or the end
    WD_WRITE_LAST,          // Waits for the last byte
    WD_READ_ADDRESS_MARK,   // The three 0xa1 have passed: reads the byte after them
    WD_WRITE_TRACK,         // Takes a byte of the format from the CPU
    WD_WRITE_TRACK_CRC,     // The second byte of a CRC
    WD_WRITE_TRACK_START,   // The track starts
    WD_READ_TRACK_START,    // The track starts
    WD_READ_TRACK_DATA      // Gives a byte of the track to the CPU
} State;

int WD_drive;
int WD_led;
uint8_t WD_track;
uint8_t WD_side;
uint8_t WD_sector;
bool WD_enabled = false;
WD_Disk* WD_disks[4];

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

// Of the track number in the ID of each sector
static const uint16_t WD_SECTOR_ID_POSITION[] = {162, 554, 946, 1338, 1730, 2122, 2514, 2906, 3298, 3690, 4082, 4474, 4866, 5258, 5650, 6042};

static State state;
static StepState step_state;
static State next_state; // After the head is loaded or a header is read
static uint32_t control; // Bits from WD_CLK to WD_IMMEDIATE
static uint32_t counter; // Steps to wait, or bytes left

static uint8_t command;
static uint8_t track;
static uint8_t sector;
static uint8_t data;
static uint8_t data_seek_register; // The track where a Seek goes
static uint16_t status; // The register, and WD_STATUS_SET_*: the bits that are added when it's read

static uint8_t header[HEADER_LENGTH];
static uint8_t header_index;

static int selected_disk_index;
static uint8_t previous_signal; // Of the disk, in the step before

static uint8_t retries; // Revolutions left

static int skipped_steps; // Of the disk, while nothing uses it

static uint64_t mark_at_head; // What is left to pass of the mark
static uint8_t byte_at_head;
static uint8_t byte_to_write; // In the next step

static int side;

static bool scl_converted; // track_0 has the catalog of the .scl
static uint8_t track_0[CATALOG_SECTORS * SECTOR_SIZE];

static int write_track_mark; // The marks that have come, or FORMAT_IN_ID
static int write_track_sector; // The one of the last ID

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
    STATE_PART(previous_signal),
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

#pragma region Disk data and images
static void led_on(int value)
{
    WD_drive = selected_disk_index;
    WD_led = value;
    if (track <= WD_disks[selected_disk_index]->last_track)
    {
        WD_track = track;
    }
    WD_side = (uint8_t)side;
    WD_sector = sector;
    led_off_count = WD_LED_TIME;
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

    memset(trd_track_0, 0, sizeof(track_0));

    disk->data_index = SCL_FILE_COUNT_OFFSET;
    read_disk_data(disk, &number_of_files, 1);

    const int entries = number_of_files > CATALOG_MAX_FILES ? CATALOG_MAX_FILES : number_of_files;

    char disk_name_array[TRD_LABEL_LENGTH + 1] = "SCL_DISK";

    int start_sector = 0;
    int start_track = 1;

    uint8_t value;
    for (int i = 0; i < entries; i++)
    {
        int n = i * TRD_ENTRY_LENGTH;

        for (int j = 0; j < ENTRY_LENGTH_IN_SECTORS; j++)
        {
            read_disk_data(disk, &value, 1);
            trd_track_0[n + j] = value;
        }

        read_disk_data(disk, &value, 1);
        trd_track_0[n + ENTRY_LENGTH_IN_SECTORS] = value;
        trd_track_0[n + ENTRY_FIRST_SECTOR] = (uint8_t)start_sector;
        trd_track_0[n + ENTRY_FIRST_TRACK] = (uint8_t)start_track;

        int new_start_track = (start_track * SECTORS_PER_TRACK + start_sector + value) / SECTORS_PER_TRACK;
        start_sector = (start_track * SECTORS_PER_TRACK + start_sector + value) - SECTORS_PER_TRACK * new_start_track;
        start_track = new_start_track;
    }

    trd_track_0[TRD_FIRST_FREE_SECTOR] = (uint8_t)start_sector;
    trd_track_0[TRD_FIRST_FREE_TRACK] = (uint8_t)start_track;
    trd_track_0[TRD_DISK_TYPE] = TRD_TYPE_80_TRACKS_2_SIDES;
    trd_track_0[TRD_FILE_COUNT] = (uint8_t)entries;
    const int free_count = EMPTY_DISK_TRACKS * SECTORS_PER_TRACK - start_track * SECTORS_PER_TRACK - start_sector;
    bytes_write16(trd_track_0 + TRD_FREE_SECTORS, (uint32_t)(free_count > 0 ? free_count : 0));
    trd_track_0[TRD_SIGNATURE] = TRD_SIGNATURE_VALUE;

    for (int i = 0; i < TRD_PASSWORD_LENGTH; i++)
    {
        trd_track_0[TRD_PASSWORD + i] = ' ';
    }

    for (int i = 0; i < TRD_LABEL_LENGTH; i++)
    {
        trd_track_0[TRD_LABEL + i] = disk_name_array[i];
    }

    disk->scl_data_offset = (SCL_ENTRIES_OFFSET + (number_of_files * SCL_ENTRY_LENGTH)) - TRACK_SIZE;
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

    if (disk->sector_buffer_index < SECTOR_BUFFER_LAST)
    {
        disk->sector_buffer_index++;
        disk->index++;
        disk->byte_at_head = disk->sector_buffer[disk->sector_buffer_index];
        return;
    }

    if (disk->index != INDEX_BEFORE_TRACK && disk->index >= TRACK_LAST_INDEX)
    {
        disk->index = INDEX_BEFORE_TRACK;
        disk->sector_buffer_index = SECTOR_BUFFER_LAST;
        disk->index_delay = INDEX_PULSE_STEPS;
        return;
    }

    disk->index++;

    const uint32_t current_sector = (disk->index - FIRST_SECTOR_INDEX) / SECTOR_LAYOUT_LENGTH;

    if (current_sector < SECTORS_PER_TRACK)
    {
        if (disk->index == WD_SECTOR_ID_POSITION[current_sector])
        {
            disk->byte_at_head = (!disk->track_index && side) ? (uint8_t)disk->track_0_side_1_data : (uint8_t)disk->track_index;
            return;
        }

        if (disk->index == (uint32_t)WD_SECTOR_ID_POSITION[current_sector] + 1)
        {
            // Side byte of the ID field
            disk->byte_at_head = (uint8_t)side;
            return;
        }

        if (disk->index == (uint32_t)(WD_SECTOR_ID_POSITION[current_sector] + ID_TO_DATA))
        {
            if ((disk->scl) && (!disk->track_index) && (!side))
            {
                if (!scl_converted)
                {
                    scl_to_trd(disk, track_0);
                    scl_converted = true;
                }

                if (current_sector < CATALOG_SECTORS)
                {
                    memcpy(disk->sector_buffer, track_0 + current_sector * SECTOR_SIZE, SECTOR_SIZE);
                }
                else
                {
                    memset(disk->sector_buffer, 0, SECTOR_SIZE);
                }
            }
            else
            {
                const int seek_pointer = (disk->track_index << (11 + disk->side_count)) + (side << 12) + (current_sector << 8) + disk->scl_data_offset;

                disk->data_index = seek_pointer;
                read_disk_data(disk, disk->sector_buffer, SECTOR_SIZE);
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

    if (disk->sector_buffer_index < SECTOR_BUFFER_LAST)
    {
        disk->sector_buffer_index++;

        disk->sector_buffer[disk->sector_buffer_index] = byte;

        if (disk->sector_buffer_index == SECTOR_BUFFER_LAST)
        {
            disk->data_index -= SECTOR_SIZE;
            write_disk_data(disk, disk->sector_buffer, SECTOR_SIZE);
        }

        disk->index++;

        return;
    }

    if (disk->index != INDEX_BEFORE_TRACK && disk->index >= TRACK_LAST_INDEX)
    {
        disk->index = INDEX_BEFORE_TRACK;
        disk->sector_buffer_index = SECTOR_BUFFER_LAST;
        disk->index_delay = INDEX_PULSE_STEPS;
        return;
    }

    disk->index++;

    const uint32_t current_sector = (disk->index - FIRST_SECTOR_INDEX) / SECTOR_LAYOUT_LENGTH;

    if (current_sector < SECTORS_PER_TRACK)
    {
        if (disk->index == (uint32_t)(WD_SECTOR_ID_POSITION[current_sector] + ID_TO_DATA))
        {
            const int seek_pointer = (disk->track_index << (11 + disk->side_count)) + (side << 12) + (current_sector << 8);

            disk->data_index = seek_pointer;
            read_disk_data(disk, disk->sector_buffer, SECTOR_SIZE);

            disk->sector_buffer[0] = byte;

            disk->sector_buffer_index = 0;
        }
    }
}
#pragma endregion

#pragma region Commands of the head (type I)
static void process(void);

// Stops the current command without an interrupt, as Force Interrupt does.
static void stop_command(void)
{
    status &= ~WD_STATUS_BUSY;
    state = WD_NONE;
    step_state = WD_STEP_IDLE;
    control &= ~(WD_WRITING | WD_DRQ);
    retries = WD_IDLE_REVOLUTIONS;
}

static void end_process(void)
{
    stop_command();
    control |= WD_INTRQ;
}

// Starts a command that moves the head: Restore, Seek or a step
static void start_type_i(void)
{
    if (command & WD_STEP_IN_OUT)
    {
        if (command & WD_STEP_OUT_BIT)
        {
            control &= ~WD_DIRECTION_IN;
        }
        else
        {
            control |= WD_DIRECTION_IN;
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
        if (command & WD_STEP_BIT)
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
            if (!(command & WD_SEEK_BIT))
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
            control |= WD_DIRECTION_IN;
        }
        else
        {
            control &= ~WD_DIRECTION_IN;
        }
        state = WD_TYPE_I_UPDATE;
    }
    process();
}

static void step_head(void)
{
    WD_Disk* disk = WD_disks[selected_disk_index];

    if (!(control & WD_DIRECTION_IN) && (disk->signal & WD_DISK_OUT_TRACK_0))
    {
        track = 0;
        state = WD_TYPE_I_END;
        process();
    }
    else
    {
        if (control & WD_DIRECTION_IN)
        {
            if (disk->track_index < disk->last_track)
            {
                disk->track_index++;
                Floppy_sound_step();
            }
        }
        else
        {
            if (disk->track_index > 0)
            {
                disk->track_index--;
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
            next_state = WD_TYPE_I_VERIFY;
            state = WD_LOAD_HEAD;
        }
        else
        {
            retries = WD_SEARCH_REVOLUTIONS;
            state = WD_FIND_HEADER;
            next_state = WD_TYPE_I_VERIFY_TRACK;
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

    if (header_index == HEADER_NOT_STARTED)
    {
        if (byte_at_head != ID_MARK)
        {
            state = WD_READ_ADDRESS_FIND;
            process();
            return;
        }
    }
    else
    {
        if (header_index < HEADER_LENGTH)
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

    if (header_index == HEADER_LENGTH - 1) // Without the mark
    {
        sector = header[0]; // Here it's the track number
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

    if (header_index != HEADER_NOT_STARTED)
    {
        if (header_index < HEADER_LENGTH)
        {
            header[header_index] = byte_at_head;
        }
    }

    header_index++;

    if (header_index == HEADER_LENGTH)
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

    if (header[HEADER_MARK] != ID_MARK)
    {
        state = WD_FIND_HEADER;
        process();
        return;
    }

    if (header[HEADER_TRACK] != track)
    {
        state = WD_FIND_HEADER;
        process();
        return;
    }

    status &= ~WD_STATUS_CRC;
    end_process();
}

// Starts Read Sector, Write Sector, Read Address, Write Track or Read Track
static void start_type_ii_iii(void)
{
    const WD_Disk* disk = WD_disks[selected_disk_index];

    if ((command & WD_COMMAND_SECTOR_MASK) == WD_COMMAND_SECTOR)
    {
        if (command & WD_WRITE_SECTOR_BIT)
        {
            if (is_write_protected(disk))
            {
                status |= WD_STATUS_PROTECTED;
                end_process();
                return;
            }
        }

        retries = WD_SEARCH_REVOLUTIONS;
        step_state = WD_STEP_WAITING_MARK;
        mark_at_head = WD_MARK;

        header_index = HEADER_NOT_STARTED;
        state = WD_READ_HEADER_BYTES;
        next_state = WD_CHECK_SECTOR_HEADER;
    }
    else if ((command & WD_COMMAND_MASK) == WD_COMMAND_READ_ADDRESS)
    {
        retries = WD_SEARCH_REVOLUTIONS;
        state = WD_READ_ADDRESS_FIND;
        process();
    }
    else if ((command & WD_COMMAND_MASK) == WD_COMMAND_WRITE_TRACK)
    {
        if (is_write_protected(disk))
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
    else if ((command & WD_COMMAND_MASK) == WD_COMMAND_READ_TRACK)
    {
        state = WD_READ_TRACK_START;
        step_state = WD_STEP_WAIT_INDEX;
    }
}

// Looks for the sector of the command: goes on to its data, or to the next header
static void check_sector_header(void)
{
    if (header[HEADER_MARK] != ID_MARK)
    {
        state = WD_FIND_HEADER;
        process();
        return;
    }

    if (header[HEADER_TRACK] != track)
    {
        state = WD_FIND_HEADER;
        process();
        return;
    }

    if (header[HEADER_SECTOR] != sector)
    {
        state = WD_FIND_HEADER;
        process();
        return;
    }

    if ((command & WD_COMPARE_SIDE_BIT) && (header[HEADER_SIDE] != ((command >> 3) & 0x1)))
    {
        state = WD_FIND_HEADER;
        process();
        return;
    }

    status &= ~WD_STATUS_CRC;

    counter = SECTOR_SIZE;

    step_state = WD_STEP_WAITING_MARK;
    mark_at_head = WD_MARK;

    if (command & WD_WRITE_SECTOR_BIT)
    {
        state = WD_WRITE_DATA_MARK;
        control |= WD_DRQ;
    }
    else
    {
        state = WD_READ_DATA_MARK;
    }
}

static void write_data_byte(void)
{
    WD_Disk* disk = WD_disks[selected_disk_index];

    if (control & WD_DRQ)
    {
        if (disk->sector_buffer_index < SECTOR_BUFFER_LAST)
        {
            disk->data_index -= SECTOR_SIZE;
            write_disk_data(disk, disk->sector_buffer, disk->sector_buffer_index);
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
    if (byte_at_head == DELETED_DATA_MARK)
    {
        status |= WD_STATUS_RECORD_TYPE;
    }
    else if (byte_at_head == DATA_MARK)
    {
        status &= ~WD_STATUS_RECORD_TYPE;
    }
    else
    {
        state = WD_FIND_HEADER;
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

        if (command & WD_MULTIPLE_BIT)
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
    WD_Disk* disk = WD_disks[selected_disk_index];

    if (control & WD_DRQ)
    {
        status |= WD_STATUS_LOST_DATA;
        end_process();
        return;
    }

    control |= WD_WRITING;
    state = WD_WRITE_TRACK;

    disk->index = INDEX_BEFORE_TRACK;
    disk->sector_buffer_index = SECTOR_BUFFER_LAST;
    disk->index_delay = 0;

    process();
}

static void write_track_byte(void)
{
    WD_Disk* disk = WD_disks[selected_disk_index];

    if (!retries)
    {
        end_process();
        return;
    }

    if (control & WD_DRQ)
    {
        if (disk->sector_buffer_index < SECTOR_BUFFER_LAST)
        {
            disk->data_index -= SECTOR_SIZE;
            write_disk_data(disk, disk->sector_buffer, disk->sector_buffer_index);
        }

        status |= WD_STATUS_LOST_DATA;
        control &= ~WD_WRITING;
        end_process();
        return;
    }

    led_on(2);

    switch (data)
    {
        case FORMAT_SECTOR_MARK:
        {
            write_track_mark++;

            byte_at_head = WD_SECTOR_MARK;
            step_state = WD_STEP_WRITE_BYTE;
            control |= WD_DRQ;
            break;
        }

        case FORMAT_CRC:
        {
            write_track_mark = 0;

            byte_at_head = 0;
            step_state = WD_STEP_WRITE_BYTE;
            state = WD_WRITE_TRACK_CRC;
            break;
        }

        default:
        {
            if (write_track_mark == FORMAT_MARK_COUNT && data == ID_MARK)
            {
                write_track_mark = FORMAT_IN_ID;
            }
            else if (write_track_mark == FORMAT_MARK_COUNT && data == DATA_MARK)
            {
                if (write_track_sector >= 1 && write_track_sector <= SECTORS_PER_TRACK)
                {
                    disk->index = WD_SECTOR_ID_POSITION[write_track_sector - 1] + ID_TO_DATA - 3; // The data starts in the third step from here
                }
            }
            else if (write_track_mark & FORMAT_IN_ID)
            {
                write_track_mark++;
                if (write_track_mark == FORMAT_IN_ID + HEADER_TRACK)
                {
                    if (track == 0 && side == 1)
                    {
                        disk->track_0_side_1_data = data;
                    }
                }
                else
                {
                    if (write_track_mark == FORMAT_IN_ID + HEADER_SECTOR)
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
        case WD_LOAD_HEAD:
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
            state = WD_HEAD_LOADED;
            step_state = WD_STEP_WAITING;
            return;
        }

        case WD_HEAD_LOADED:
        {
            control |= WD_HLT;
            state = next_state;
            process();
            return;
        }

        case WD_TYPE_I_SET_HEAD:
        {
            if (command & WD_HEAD_BIT)
            {
                next_state = WD_TYPE_I_COMMAND;
                state = WD_LOAD_HEAD;
            }
            else
            {
                control &= ~(WD_HLD | WD_HLT);
                state = WD_TYPE_I_COMMAND;
            }
            process();
            return;
        }

        case WD_TYPE_I_COMMAND:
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
            if (control & WD_DIRECTION_IN)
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

        case WD_TYPE_I_VERIFY:
        {
            retries = WD_SEARCH_REVOLUTIONS;
            state = WD_FIND_HEADER;
            next_state = WD_TYPE_I_VERIFY_TRACK;
            process();
            return;
        }

        case WD_FIND_HEADER:
        {
            if (!retries)
            {
                status |= WD_STATUS_SEEK;
                end_process();
                return;
            }

            step_state = WD_STEP_WAITING_MARK;
            mark_at_head = WD_MARK;

            header_index = HEADER_NOT_STARTED;
            state = WD_READ_HEADER_BYTES;
            return;
        }

        case WD_READ_ADDRESS_FIND:
        {
            if (!retries)
            {
                status |= WD_STATUS_SEEK;
                end_process();
                return;
            }

            step_state = WD_STEP_WAITING_MARK;
            mark_at_head = WD_MARK;

            header_index = HEADER_NOT_STARTED;
            state = WD_READ_ADDRESS_MARK;
            return;
        }

        case WD_READ_ADDRESS_MARK:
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

        case WD_TYPE_I_VERIFY_TRACK:
        {
            verify_track();
            return;
        }

        case WD_TYPE_II_SET_HEAD:
        {
            next_state = WD_TYPE_II_COMMAND;
            state = WD_LOAD_HEAD;
            process();
            return;
        }

        case WD_TYPE_II_COMMAND:
        {
            start_type_ii_iii();
            return;
        }

        case WD_CHECK_SECTOR_HEADER:
        {
            check_sector_header();
            return;
        }

        case WD_READ_DATA_MARK:
        {
            step_state = WD_STEP_READ_BYTE;
            state = WD_CHECK_DATA_MARK;
            return;
        }

        case WD_WRITE_DATA_MARK:
        {
            step_state = WD_STEP_WRITE_BYTE;
            state = WD_WRITE_DATA;
            control |= WD_WRITING;
            byte_at_head = (command & WD_DELETED_BIT) ? DELETED_DATA_MARK : DATA_MARK;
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

            if (command & WD_MULTIPLE_BIT)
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

        case WD_CHECK_DATA_MARK:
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
    const WD_Disk* disk = WD_disks[selected_disk_index];

    uint32_t steps = skipped_steps;
    skipped_steps = 0;

    if (steps == 0 || disk == NULL ||
        step_state != WD_STEP_IDLE || (control & (WD_HLD | WD_HLT)) != 0)
    {
        return;
    }

    while (steps--)
    {
        disk_step_read();
    }

    previous_signal = disk->signal;
}

static void count_revolution(uint8_t changed_signal, uint8_t signal)
{
    if (retries && (changed_signal & WD_DISK_OUT_INDEX) && (signal & WD_DISK_OUT_INDEX))
    {
        if (!--retries)
        {
            process();
        }
    }
}

static void write_step(uint8_t changed_signal, uint8_t signal)
{
    count_revolution(changed_signal, signal);

    byte_to_write = byte_at_head;
    process();
}
#pragma endregion

#pragma region Ports, clock and state
// The command that stops another one
static void force_interrupt(uint8_t value)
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
        control &= ~(WD_INTRQ | WD_FORCED_INTRQ);
    }
    else
    {
        if (value & 0x8)
        {
            control |= WD_FORCED_INTRQ;
        }
        else
        {
            control = (control & 0xffff) | ((value & 0xf) << 16); // Set conditions
        }
    }
}

static void start_command(uint8_t value)
{
    control &= ~(WD_INTRQ | WD_FORCED_INTRQ);

    command = value;

    if (WD_disks[selected_disk_index] && (control & (WD_POWER_0 << selected_disk_index)))
    {
        if (command & WD_NOT_TYPE_I)
        {
            if ((command & WD_COMMAND_SECTOR_MASK) == WD_COMMAND_SECTOR ||
                (command & ~WD_VERIFY_BIT) == WD_COMMAND_READ_ADDRESS ||
                (command & ~WD_VERIFY_BIT) == WD_COMMAND_WRITE_TRACK ||
                (command & ~WD_VERIFY_BIT) == WD_COMMAND_READ_TRACK)
            {
                state = WD_TYPE_II_SET_HEAD;
                status = WD_STATUS_BUSY;

                if (command & WD_VERIFY_BIT)
                {
                    step_state = WD_STEP_WAITING;
                    counter = WD_HEAD_SETTLE_STEPS;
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
            state = WD_TYPE_I_SET_HEAD;
            process();
        }
    }
    else
    {
        status = WD_STATUS_NOT_READY;
        control |= WD_INTRQ;
    }
}

static void write_command(uint8_t value)
{
    if ((value & WD_COMMAND_MASK) == WD_COMMAND_FORCE_INTERRUPT)
    {
        force_interrupt(value);
    }
    else if (!(status & WD_STATUS_BUSY))
    {
        start_command(value);
    }
}

// The port of the interface: the drive, the side and the reset of the controller
static void write_system(uint8_t value)
{
    if (!(value & SYSTEM_NO_RESET))
    {
        WD_reset();
    }

    const WD_Disk* disk = WD_disks[selected_disk_index];

    if (selected_disk_index != (value & SYSTEM_DRIVE_MASK))
    {
        selected_disk_index = value & SYSTEM_DRIVE_MASK;
        disk = WD_disks[selected_disk_index];
        if (disk != NULL && side && disk->side_count == 1)
        {
            side = 0;
        }
        scl_converted = false;
    }

    if (value & SYSTEM_TEST)
    {
        control |= WD_TEST;
    }
    else
    {
        control &= ~WD_TEST;
    }

    if (value & SYSTEM_SIDE_0)
    {
        side = 0;
    }
    else
    {
        if (disk != NULL)
        {
            side = disk->side_count == 1 ? 0 : 1;
        }
        else
        {
            side = 1;
        }
    }

    if (value & SYSTEM_DOUBLE_DENSITY)
    {
        control |= WD_DDEN;
    }
    else
    {
        control &= ~WD_DDEN;
    }
}

void WD_io_write(uint16_t port, uint8_t value)
{
    switch (port & BETA_DISK_PORT_MASK)
    {
        case BETA_DISK_PORT_STATUS:
            write_command(value);
            break;

        case BETA_DISK_PORT_TRACK:
            track = value;
            break;

        case BETA_DISK_PORT_SECTOR:
            sector = value;
            break;

        case BETA_DISK_PORT_DATA:
            data = value;
            control &= ~WD_DRQ;
            break;

        case BETA_DISK_PORT_SYSTEM:
            write_system(value);
            break;
    }
}

uint8_t WD_io_read(uint16_t port)
{
    switch (port & BETA_DISK_PORT_MASK)
    {
        case BETA_DISK_PORT_STATUS:
        {
            control &= ~WD_INTRQ;

            catch_up_idle_steps();

            const WD_Disk* disk = WD_disks[selected_disk_index];
            uint8_t r = (uint8_t)(status & 0xff);

            if (disk)
            {
                if (status & WD_STATUS_SET_WP)
                {
                    if (is_write_protected(disk))
                    {
                        r |= WD_STATUS_PROTECTED;
                    }
                    else
                    {
                        r &= ~WD_STATUS_PROTECTED;
                    }
                }

                if ((status & WD_STATUS_SET_TRACK_0) && (disk->signal & WD_DISK_OUT_TRACK_0))
                {
                    r |= WD_STATUS_TRACK_0;
                }

                if ((status & WD_STATUS_SET_INDEX) && (disk->signal & WD_DISK_OUT_INDEX))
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
        }

        case BETA_DISK_PORT_TRACK:
            return track;

        case BETA_DISK_PORT_SECTOR:
            return sector;

        case BETA_DISK_PORT_DATA:
            control &= ~WD_DRQ;
            return data;

        case BETA_DISK_PORT_SYSTEM:
        {
            uint8_t v = 0;
            if (control & WD_DRQ)
            {
                v |= SYSTEM_READ_DRQ;
            }
            if (control & (WD_INTRQ | WD_FORCED_INTRQ))
            {
                v |= SYSTEM_READ_INTRQ;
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
    const WD_Disk* disk = WD_disks[selected_disk_index];

    if (disk)
    {
        if ((control & WD_WRITING) && !is_write_protected(disk))
        {
            disk_step_write(byte_to_write);
            disk_mark = 0;
        }
        else
        {
            disk_step_read();
            disk_mark = disk->byte_at_head;
        }

        signal = disk->signal;
    }

    const uint8_t changed_signal = signal ^ previous_signal;
    previous_signal = signal;

    switch (step_state)
    {
        case WD_STEP_IDLE:
        {
            if (retries && (changed_signal & WD_DISK_OUT_INDEX) && (signal & WD_DISK_OUT_INDEX))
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
            count_revolution(changed_signal, signal);

            if ((mark_at_head & 0xff) == disk_mark)
            {
                mark_at_head >>= 8;
                if (!mark_at_head)
                {
                    process();

                    if (control & WD_WRITING)
                    {
                        write_step(changed_signal, signal);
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
            count_revolution(changed_signal, signal);

            byte_at_head = disk_mark;
            process();
            byte_at_head = 0;

            break;
        }

        case WD_STEP_WRITE_BYTE:
        case WD_STEP_WRITE_RAW:
            write_step(changed_signal, signal);
            break;

        case WD_STEP_LAST_WRITE_BYTE:
            process();
            break;

        case WD_STEP_WAIT_INDEX:
        {
            if ((changed_signal & WD_DISK_OUT_INDEX) && (signal & WD_DISK_OUT_INDEX))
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
// What the image says of its disk. Returns false if it isn't a right image
static bool set_geometry(WD_Disk* disk)
{
    uint8_t disk_type;

    static const uint8_t signature[SCL_FILE_COUNT_OFFSET] = { 'S', 'I', 'N', 'C', 'L', 'A', 'I', 'R' };

    if (disk->data_length >= (int)sizeof(signature) && memcmp(disk->data, signature, sizeof(signature)) == 0)
    {
        if (disk->data_length < SCL_ENTRIES_OFFSET || disk->data[SCL_FILE_COUNT_OFFSET] > CATALOG_MAX_FILES ||
            disk->data_length < SCL_ENTRIES_OFFSET + disk->data[SCL_FILE_COUNT_OFFSET] * SCL_ENTRY_LENGTH)
        {
            return false;
        }

        disk->scl = true;
        disk->write_protect = true;
        disk_type = TRD_TYPE_80_TRACKS_2_SIDES;
    }
    else
    {
        if (disk->data_length <= TRD_DISK_TYPE)
        {
            return false;
        }

        disk->scl = false;
        disk->write_protect = false;
        disk->scl_data_offset = 0;
        disk_type = disk->data[TRD_DISK_TYPE];
    }

    switch (disk_type)
    {
        case TRD_TYPE_80_TRACKS_2_SIDES:
            disk->last_track = 79;
            disk->side_count = 2;
            break;
        case TRD_TYPE_40_TRACKS_2_SIDES:
            disk->last_track = 39;
            disk->side_count = 2;
            break;
        case TRD_TYPE_80_TRACKS_1_SIDE:
            disk->last_track = 79;
            disk->side_count = 1;
            break;
        case TRD_TYPE_40_TRACKS_1_SIDE:
            disk->last_track = 39;
            disk->side_count = 1;
            break;
        default:
            return false;
    }

    return true;
}

// A .trd can have more tracks than its type says, or be cut after the last ones with data
static bool complete_image(WD_Disk* disk)
{
    const uint32_t bytes_per_track = (uint32_t)disk->side_count * TRACK_SIZE;
    const uint32_t tracks_needed = (disk->data_length + bytes_per_track - 1) / bytes_per_track;

    if (tracks_needed > (uint32_t)disk->last_track + 1 && tracks_needed <= TRACKS_MAX)
    {
        disk->last_track = (uint16_t)(tracks_needed - 1);
    }

    const int full_size = (int)((disk->last_track + 1) * bytes_per_track);
    if (full_size > disk->data_size)
    {
        uint8_t* full_data = realloc(disk->data, full_size);
        if (full_data == NULL)
        {
            return false;
        }

        memset(full_data + disk->data_size, 0, full_size - disk->data_size);
        disk->data = full_data;
        disk->data_size = full_size;
    }

    return true;
}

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

    if (!set_geometry(disk) || (!disk->scl && !complete_image(disk)))
    {
        free(disk->path);
        free(disk->data);
        free(disk);
        return false;
    }

    disk->data_index = 0;

    disk->track_0_side_1_data = 0;
    disk->sector_buffer_index = SECTOR_BUFFER_LAST;

    WD_disks[unit] = disk;
    Rewind_clear();

    control |= WD_POWER_0 << unit;

    return true;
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
    if (disk->side_count == 2 && (disk_type == TRD_TYPE_80_TRACKS_1_SIDE || disk_type == TRD_TYPE_40_TRACKS_1_SIDE))
    {
        return write_side_0(path, disk);
    }

    return File_write(path, disk->data, disk->data_length) == FILE_WRITE_OK;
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
    image[TRD_DISK_TYPE] = TRD_TYPE_80_TRACKS_2_SIDES;
    bytes_write16(image + TRD_FREE_SECTORS, (EMPTY_DISK_TRACKS - 1) * TRACK_SIZE / SECTOR_SIZE);
    image[TRD_SIGNATURE] = TRD_SIGNATURE_VALUE;
    memset(image + TRD_PASSWORD, ' ', TRD_PASSWORD_LENGTH);
    memset(image + TRD_LABEL, ' ', TRD_LABEL_LENGTH);

    return insert_image(unit, image, length, NULL);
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
