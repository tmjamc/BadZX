#include "u_pd_765_a_internal.h"

#include <stdlib.h>
#include <string.h>
#include "ula.h"
#include "rzx.h"
#include "rewind.h"
#include "state_parts.h"
#include "models.h"
#include "random.h"
#include "floppy_sound.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// A byte takes 32 us
#define UPD_BYTE_TACTS             114
#define UPD_TRACK_BYTES            6250
#define UPD_REVOLUTION_TICKS       6250
#define UPD_TIMEOUT_TICKS          (2 * UPD_REVOLUTION_TICKS)
#define UPD_SPIN_UP_TICKS          (2 * UPD_REVOLUTION_TICKS)
#define UPD_SPIN_DOWN_TICKS        (3 * UPD_REVOLUTION_TICKS / 2)
#define UPD_LED_TIME               40000
#define UPD_RECALIBRATE_STEPS      77
#define UPD_UNREADABLE_THRESHOLD   10
#define UPD_UNIT_MASK              1
#define PORT_1FFD_MOTOR            0x08
#define UPD_MAX_JUMP_TACTS         (10 * 3547000LL)

// Parameters of the SPECIFY command sent by the +3 ROM: step rate of 12 ms, head unload 480 ms, head load 4 ms, no DMA
#define UPD_PLUS3_SPECIFY_1        0xaf
#define UPD_PLUS3_SPECIFY_2        0x03

#define UPD_LOAD_FACT              2
#define UPD_HEAD_FACT              16
#define UPD_STEP_FACT              34

// The main status register
#define MSR_RQM                    0x80
#define MSR_DIO                    0x40
#define MSR_EXM                    0x20
#define MSR_CB                     0x10

// The status registers, with the names of the datasheet
#define ST0_IC_ABNORMAL            0x40
#define ST0_IC_INVALID             0x80
#define ST0_IC_READY               0xc0
#define ST0_SE                     0x20
#define ST0_EC                     0x10
#define ST0_NR                     0x08

#define ST1_EN                     0x80
#define ST1_DE                     0x20
#define ST1_OR                     0x10
#define ST1_ND                     0x04
#define ST1_NW                     0x02
#define ST1_MA                     0x01

#define ST2_CM                     0x40
#define ST2_DD                     0x20
#define ST2_WC                     0x10
#define ST2_SH                     0x08
#define ST2_SN                     0x04
#define ST2_BC                     0x02
#define ST2_MD                     0x01

#define ST3_WP                     0x40
#define ST3_RY                     0x20
#define ST3_T0                     0x10
#define ST3_TS                     0x08

#define CMD_READ_TRACK             0x02
#define CMD_SPECIFY                0x03
#define CMD_SENSE_DRIVE            0x04
#define CMD_WRITE_DATA             0x05
#define CMD_READ_DATA              0x06
#define CMD_RECALIBRATE            0x07
#define CMD_SENSE_INTERRUPT        0x08
#define CMD_WRITE_DELETED          0x09
#define CMD_READ_ID                0x0a
#define CMD_READ_DELETED           0x0c
#define CMD_FORMAT_TRACK           0x0d
#define CMD_SEEK                   0x0f
#define CMD_VERSION                0x10
#define CMD_SCAN_EQUAL             0x11
#define CMD_SCAN_LOW_OR_EQUAL      0x19
#define CMD_SCAN_HIGH_OR_EQUAL     0x1d

#define GAP4A_IAM_GAP1             (80 + 12 + 4 + 50)
#define ID_FIELD_BYTES             (12 + 4 + 4 + 2)
#define ID_TO_DATA_BYTES           (22 + 12 + 4)

#define STATE_PART_COUNT ((int)(sizeof(STATE_PARTS) / sizeof(STATE_PARTS[0])))

// Phase of the controller: waiting, receiving a command, running it or sending its result
typedef enum
{
    PHASE_IDLE = 0,
    PHASE_COMMAND,
    PHASE_EXECUTION,
    PHASE_RESULT
} Phase;

// Step of the execution phase, advanced by exec_tick
typedef enum
{
    EXEC_NONE = 0,
    EXEC_SEARCH,          // Waiting for the ID of the sector
    EXEC_GAP,             // Between the ID and the data
    EXEC_TRANSFER,
    EXEC_AFTER_DATA,      // The CRC, and what the CPU doesn't take of the sector
    EXEC_WAIT_INDEX,      // Read Track and Format
    EXEC_READ_TRACK_WAIT, // For the next sector of the track
    EXEC_FORMAT_GAP,
    EXEC_FORMAT_ID,
    EXEC_FORMAT_FILL,
    EXEC_FORMAT_END,      // Until the end of the track
    EXEC_HEAD_LOAD
} ExecState;

// Head movement of a drive: none, a SEEK or a RECALIBRATE
typedef enum
{
    SEEK_NONE = 0,
    SEEK_SEEK,
    SEEK_RECALIBRATE
} SeekKind;

typedef struct
{
    uint8_t cylinder;          // Where the head is
    uint8_t heads;
    uint8_t cylinder_count;
    bool flipped;
    bool ready;
    bool ready_target;
    uint32_t ready_counter;
    uint32_t pos;              // Of the head in the track, in bytes
    uint8_t head;
    uint8_t present_cylinder;  // PCN and NCN in the datasheet: where the controller believes that the head is, and where it goes
    uint8_t new_cylinder;
    uint8_t recalibrate_start; // The present cylinder before a RECALIBRATE
    SeekKind seek_kind;
    SeekKind pending_kind;     // Command received while the head was moving
    uint8_t pending_target;
    uint32_t counter;
    bool interrupt_pending;
    uint8_t interrupt_st0;
} Drive;

int UPD_drive;
int UPD_led;
uint8_t UPD_track;
uint8_t UPD_side;
uint8_t UPD_sector;
bool UPD_motor = false;
bool UPD_speedlock_hack = true;
UPD_Disk* UPD_disks[4];

static Drive drives[4] =
{
    { .heads = 2, .cylinder_count = 83 }, { .heads = 2, .cylinder_count = 83 },
    { .heads = 2, .cylinder_count = 83 }, { .heads = 2, .cylinder_count = 83 }
};

static Phase phase;
static uint8_t command[9];
static int command_index;
static int command_length;
static uint8_t result[7];
static int result_length;
static int result_index;

static bool drq; // Data request: a byte waits for the CPU, or the controller waits for one of it
static uint8_t data_register;
static bool interrupt_result;

static int step_ms;
static int head_unload_ms;
static int head_load_ms;
static bool non_dma;

static bool head_loaded;
static uint32_t head_unload_counter;

static int speedlock;
static uint32_t last_sector_read;

static uint32_t tact_counter;
static int64_t last_sync;
static int led_off_count;

// The command that is being run
static struct
{
    ExecState state;
    ExecState first_state;     // After loading the head
    uint8_t code;
    bool mt, mf, sk;           // Bits of the command: both sides, double density (MFM), skip the sectors with the other data mark
    bool from_cpu;             // The data goes from the CPU to the controller: to write, or to compare it
    bool write;
    bool scan;
    uint8_t unit, head;
    uint8_t c, h, r, n;        // The ID of the sector: cylinder, head, record (its number) and size
    uint8_t eot, dtl;          // The last sector, and the bytes to read of one with N = 0. In a scan, dtl is the step between sectors
    uint8_t st1, st2;
    int revolutions;
    bool wrong_cylinder;
    bool bad_cylinder;
    UPD_Track* track;
    UPD_Sector* sector;
    uint32_t data_offset;      // Of the copy of the sector that is being read
    uint32_t length;
    uint32_t index;
    uint32_t counter;
    uint32_t stall;            // Time without the CPU taking or sending a byte
    bool skipping;
    bool stop_after_sector;    // Its data mark is the other one
    bool crc_error;
    bool terminal_count;       // TC in the datasheet. Nothing sets it
    int scan_comparison;       // The disk against the CPU, in the first byte that is different: -1, 0 or 1
    int read_track_sector;
    uint8_t format_sector_count;
    int format_sector_index;
    uint8_t format_ids[UPD_MAX_SECTORS][4];
} op;

// Every variable of the controller, for UPD_get_state. The pointers of op are to the disk
static const State_Part STATE_PARTS[] =
{
    STATE_PART(drives),
    STATE_PART(phase),
    STATE_PART(command),
    STATE_PART(command_index),
    STATE_PART(command_length),
    STATE_PART(result),
    STATE_PART(result_length),
    STATE_PART(result_index),
    STATE_PART(drq),
    STATE_PART(data_register),
    STATE_PART(interrupt_result),
    STATE_PART(step_ms),
    STATE_PART(head_unload_ms),
    STATE_PART(head_load_ms),
    STATE_PART(non_dma),
    STATE_PART(head_loaded),
    STATE_PART(head_unload_counter),
    STATE_PART(speedlock),
    STATE_PART(last_sector_read),
    STATE_PART(tact_counter),
    STATE_PART(last_sync),
    STATE_PART(led_off_count),
    STATE_PART(op),
    STATE_PART(UPD_drive),
    STATE_PART(UPD_led),
    STATE_PART(UPD_track),
    STATE_PART(UPD_side),
    STATE_PART(UPD_sector),
    STATE_PART(UPD_motor),
    STATE_PART(UPD_speedlock_hack)
};

#pragma region Drive, head and tracks
static inline uint32_t ms_to_ticks(int ms)
{
    return (uint32_t)ms * 125 / 4;
}

static inline bool drive_ready(int unit)
{
    return drives[unit].ready;
}

static inline bool unreadable(int unit)
{
    const UPD_Disk* disk = UPD_disks[unit];
    return disk && disk->track_count > drives[unit].cylinder_count + UPD_UNREADABLE_THRESHOLD;
}

static inline int media_head(int unit, int head)
{
    const Drive* drive = &drives[unit];
    const int h = drive->heads == 1 ? 0 : head;
    return drive->flipped ? 1 - h : h;
}

static UPD_Track* get_track(int unit, int head)
{
    UPD_Disk* disk = UPD_disks[unit];

    if (disk == NULL || unreadable(unit))
    {
        return NULL;
    }

    const int side = media_head(unit, head);

    if (drives[unit].cylinder >= disk->track_count || side >= disk->side_count)
    {
        return NULL;
    }

    UPD_Track* track = &disk->tracks[drives[unit].cylinder][side];
    return track->sector_count ? track : NULL;
}

static void layout_track(UPD_Track* track)
{
    if (track->layout_valid)
    {
        return;
    }

    uint32_t pos = GAP4A_IAM_GAP1;

    for (int i = 0; i < track->sector_count; i++)
    {
        pos += ID_FIELD_BYTES;
        track->id_end[i] = pos;
        pos += ID_TO_DATA_BYTES;
        track->data_start[i] = pos;
        pos += track->sectors[i].size + 2 + track->gap3;
    }

    track->length = pos > UPD_TRACK_BYTES ? pos : UPD_TRACK_BYTES;
    track->layout_valid = true;
}

static uint32_t drive_track_length(int unit)
{
    UPD_Track* track = get_track(unit, drives[unit].head);

    if (track == NULL)
    {
        return UPD_TRACK_BYTES;
    }

    layout_track(track);
    return track->length;
}

static void jitter_position(int unit, int fact)
{
    Drive* drive = &drives[unit];
    const int64_t length = drive_track_length(unit);
    const int64_t delta = length / fact + length * ((Random_next() % 10) + (Random_next() % 10) - 9) / fact / 100;

    drive->pos = (uint32_t)((((int64_t)drive->pos + delta) % length + length) % length);
}

static inline uint32_t step_ticks(void)
{
    return ms_to_ticks(step_ms);
}

// The times are doubled because the controller of the +3 runs at 4 MHz: the ones in the datasheet are for 8 MHz
static void specify(uint8_t parameter_1, uint8_t parameter_2)
{
    // Head unload and head load times
    const int hut = parameter_1 & 0x0f;
    const int hld = parameter_2 & 0xfe;

    step_ms = (16 - (parameter_1 >> 4)) * 2;
    head_unload_ms = (hut ? hut << 4 : 128) * 2;
    head_load_ms = (hld ? hld : 256) * 2;
    non_dma = (parameter_2 & 1) != 0;
}

static void led_sector(const UPD_Track* track, const UPD_Sector* sector)
{
    UPD_sector = (uint8_t)((sector - track->sectors) + 1);
}

static void led_on(int unit)
{
    UPD_drive = unit;
    UPD_led = 1;
    UPD_track = drives[unit].cylinder;
    UPD_side = (uint8_t)media_head(unit, op.head);
    UPD_sector = (op.track != NULL && op.track->sector_count) ? 1 : 0;
    led_off_count = UPD_LED_TIME;
}

// While a recording plays nothing is written: it would change the disk that is inserted now, and again each time the playback goes back
static bool is_write_protected(const UPD_Disk* disk)
{
    return disk->write_protect || Rzx_playing || Rewind_previewing;
}

static uint8_t drive_st3(int unit, int head)
{
    const Drive* drive = &drives[unit];
    uint8_t st3 = (uint8_t)((head << 2) | unit);

    if (UPD_disks[unit] && is_write_protected(UPD_disks[unit]))
    {
        st3 |= ST3_WP;
    }

    if (drive->ready)
    {
        st3 |= ST3_RY;
    }

    if (drive->cylinder == 0)
    {
        st3 |= ST3_T0;
    }

    return st3;
}
#pragma endregion

#pragma region Results and interrupts
static void update_ready(int unit)
{
    Drive* drive = &drives[unit];

    if (UPD_disks[unit] == NULL)
    {
        drive->ready = drive->ready_target = false;
        return;
    }

    const bool target = UPD_motor;

    if (target != drive->ready_target)
    {
        drive->ready_target = target;
        drive->ready_counter = target ? UPD_SPIN_UP_TICKS : UPD_SPIN_DOWN_TICKS;
    }

    if (drive->ready != drive->ready_target)
    {
        if (drive->ready_counter > 0)
        {
            drive->ready_counter--;
        }

        if (drive->ready_counter == 0)
        {
            drive->ready = drive->ready_target;
        }
    }
}

static void begin_result(int length, bool interrupt)
{
    phase = PHASE_RESULT;
    op.state = EXEC_NONE;
    drq = false;
    result_length = length;
    result_index = 0;
    interrupt_result = interrupt;
}

static void finish(uint8_t ic, uint8_t st1, uint8_t st2)
{
    op.st1 |= st1;
    op.st2 |= st2;

    result[0] = (uint8_t)(ic | (op.head << 2) | op.unit);
    result[1] = op.st1;
    result[2] = op.st2;
    result[3] = op.c;
    result[4] = op.h;
    result[5] = op.r;
    result[6] = op.n;

    if (head_loaded)
    {
        head_unload_counter = ms_to_ticks(head_unload_ms);
    }

    begin_result(7, true);
}
#pragma endregion

#pragma region Seeks
static void start_seek(int unit, uint8_t target, bool recalibrate);

static void seek_done(int unit, uint8_t st0)
{
    Drive* drive = &drives[unit];

    drive->seek_kind = SEEK_NONE;

    if (drive->pending_kind != SEEK_NONE)
    {
        const SeekKind kind = drive->pending_kind;
        const uint8_t target = drive->pending_target;

        drive->pending_kind = SEEK_NONE;
        start_seek(unit, target, kind == SEEK_RECALIBRATE);
        return;
    }

    drive->interrupt_st0 = st0;
    drive->interrupt_pending = true;
}

static void seek_eval(int unit)
{
    Drive* drive = &drives[unit];
    const bool at_track_0 = drive->cylinder == 0;

    if (drive->present_cylinder == drive->new_cylinder && drive->seek_kind == SEEK_RECALIBRATE && !at_track_0)
    {
        // Recalibrate failed: not at the track 0 after 77 steps
        seek_done(unit, (uint8_t)(ST0_IC_ABNORMAL | ST0_SE | ST0_EC | unit));
    }
    else if (drive->present_cylinder == drive->new_cylinder || (drive->seek_kind == SEEK_RECALIBRATE && at_track_0))
    {
        if (drive->seek_kind == SEEK_RECALIBRATE)
        {
            drive->present_cylinder = 0;
        }

        seek_done(unit, (uint8_t)(ST0_SE | unit));
    }
    else if (!drive->ready)
    {
        if (drive->seek_kind == SEEK_RECALIBRATE)
        {
            drive->present_cylinder = (uint8_t)(drive->recalibrate_start - (UPD_RECALIBRATE_STEPS - drive->present_cylinder));
        }

        seek_done(unit, (uint8_t)(ST0_IC_READY | ST0_SE | ST0_NR | unit));
    }
    else
    {
        const bool out = drive->present_cylinder > drive->new_cylinder;

        // The head stops at the end stops, the controller keeps counting
        if (out)
        {
            if (drive->cylinder > 0)
            {
                drive->cylinder--;
                Floppy_sound_step();
            }
        }
        else if (drive->cylinder + 1 < drive->cylinder_count)
        {
            drive->cylinder++;
            Floppy_sound_step();
        }

        drive->present_cylinder = (uint8_t)(drive->present_cylinder + (out ? -1 : 1));
        jitter_position(unit, UPD_STEP_FACT);
        drive->counter = step_ticks();
    }
}

static void seek_tick(int unit)
{
    Drive* drive = &drives[unit];

    if (drive->seek_kind == SEEK_NONE)
    {
        return;
    }

    if (drive->counter > 1)
    {
        drive->counter--;
        return;
    }

    seek_eval(unit);
}

static void start_seek(int unit, uint8_t target, bool recalibrate)
{
    Drive* drive = &drives[unit];

    if (drive->seek_kind != SEEK_NONE)
    {
        drive->pending_kind = recalibrate ? SEEK_RECALIBRATE : SEEK_SEEK;
        drive->pending_target = target;
        return;
    }

    drive->interrupt_pending = false;

    if (recalibrate)
    {
        drive->recalibrate_start = drive->present_cylinder;
        drive->present_cylinder = UPD_RECALIBRATE_STEPS;
        drive->new_cylinder = 0;
        drive->seek_kind = SEEK_RECALIBRATE;
    }
    else
    {
        drive->new_cylinder = target;
        drive->seek_kind = SEEK_SEEK;
    }

    seek_eval(unit);
}
#pragma endregion

#pragma region Search of a sector
static void search_failed(void)
{
    uint8_t st1 = 0;
    uint8_t st2 = 0;

    // No usable ID field was found in two revolutions: the controller reports "missing address mark" together
    // with "no data", on unformatted tracks and on formatted ones (this is what Fuse does too)
    st1 = ST1_MA | ST1_ND;

    if (op.code != CMD_READ_ID && op.track != NULL)
    {
        if (op.bad_cylinder)
        {
            st2 |= ST2_BC;
        }
        else if (op.wrong_cylinder)
        {
            st2 |= ST2_WC;
        }
    }

    finish(ST0_IC_ABNORMAL, st1, st2);
}

static void start_search(void)
{
    op.revolutions = 0;
    op.wrong_cylinder = op.bad_cylinder = false;
    op.state = EXEC_SEARCH;
}

static void enter_state(ExecState state)
{
    if (state == EXEC_SEARCH)
    {
        start_search();
    }
    else
    {
        op.state = state;
    }
}

static void start_exec(ExecState first)
{
    phase = PHASE_EXECUTION;
    drq = false;
    op.stall = 0;
    op.first_state = first;

    if (!head_loaded)
    {
        head_loaded = true;
        head_unload_counter = 0;
        op.counter = ms_to_ticks(head_load_ms);
        op.state = EXEC_HEAD_LOAD;
        jitter_position(op.unit, UPD_HEAD_FACT);
    }
    else
    {
        enter_state(first);
    }
}

static uint32_t transfer_length(const UPD_Sector* sector)
{
    if (op.n == 0)
    {
        return op.dtl > sector->size ? sector->size : op.dtl;
    }

    return sector->size;
}

static void begin_sector(UPD_Sector* sector)
{
    op.sector = sector;
    led_sector(op.track, sector);
    op.skipping = false;
    op.stop_after_sector = false;
    op.crc_error = false;
    op.index = 0;
    op.stall = 0;
    op.scan_comparison = 0;
    op.length = transfer_length(sector);

    if (sector->st2 & ST2_MD)
    {
        // No data address mark
        finish(ST0_IC_ABNORMAL, 0, ST2_MD);
        return;
    }

    if (!op.write)
    {
        const bool deleted = (sector->st2 & ST2_CM) != 0;
        const bool want_deleted = (op.code == CMD_READ_DELETED);

        if (deleted != want_deleted)
        {
            op.st2 |= ST2_CM;

            if (op.sk)
            {
                op.skipping = true;
                op.counter = ID_TO_DATA_BYTES + sector->size + 2;
                op.state = EXEC_AFTER_DATA;
                return;
            }

            op.stop_after_sector = true;
        }

        op.data_offset = (uint32_t)sector->copy_index * sector->size;

        if (sector->copies > 1)
        {
            sector->copy_index = (uint8_t)((sector->copy_index + 1) % sector->copies);
        }
    }
    else
    {
        op.data_offset = 0;
        drq = true;
    }

    if (op.scan)
    {
        drq = true;
    }

    op.counter = ID_TO_DATA_BYTES;
    op.state = EXEC_GAP;
}

static void id_found(int index)
{
    UPD_Track* track = op.track;
    UPD_Sector* sector = &track->sectors[index];
    const bool id_crc_error = (sector->st1 & ST1_DE) && !(sector->st2 & ST2_DD);

    if (op.code == CMD_READ_ID)
    {
        led_sector(track, sector);
        op.c = sector->c;
        op.h = sector->h;
        op.r = sector->r;
        op.n = sector->n;

        if (id_crc_error)
        {
            finish(ST0_IC_ABNORMAL, ST1_DE | ST1_ND, 0);
        }
        else
        {
            finish(0, 0, 0);
        }

        return;
    }

    if (sector->c != op.c || sector->h != op.h || sector->r != op.r || sector->n != op.n)
    {
        if (sector->r == op.r && sector->c != op.c)
        {
            op.wrong_cylinder = true;

            if (sector->c == 0xff)
            {
                op.bad_cylinder = true;
            }
        }

        return;
    }

    if (id_crc_error)
    {
        return;
    }

    begin_sector(sector);
}

static void advance_sector(void)
{
    // The first sector is always processed, the command goes on only while EOT > R
    if (op.r >= op.eot)
    {
        UPD_Disk* disk = UPD_disks[op.unit];

        if (op.mt && op.head == 0 && disk && disk->side_count == 2 && drives[op.unit].heads == 2)
        {
            op.head = 1;
            op.h ^= 1;
            op.r = 1;
            drives[op.unit].head = 1;
            UPD_side = (uint8_t)media_head(op.unit, 1);
            op.track = op.mf ? get_track(op.unit, 1) : NULL;
            if (op.track)
            {
                layout_track(op.track);
            }

            start_search();
            return;
        }

        if (op.scan)
        {
            finish(0, 0, ST2_SN);
        }
        else
        {
            finish(ST0_IC_ABNORMAL, ST1_EN, 0);
        }

        return;
    }

    op.r = (uint8_t)(op.r + (op.scan ? op.dtl : 1));
    start_search();
}

static void read_track_sector_done(const UPD_Sector* sector)
{
    // A data CRC error is reported but does not stop the command
    if ((sector->st2 & ST2_DD) || op.crc_error)
    {
        op.st1 |= ST1_DE;
        op.st2 |= ST2_DD;
    }

    // The expected R advances with every sector read; EOT counts the sectors left. The sectors are taken
    // in the order they pass under the head, going round the track as many times as needed.
    op.r++;
    op.eot--;
    op.read_track_sector = (op.read_track_sector + 1) % op.track->sector_count;

    if (op.terminal_count || op.eot == 0)
    {
        finish(0, 0, 0);
    }
    else
    {
        op.state = EXEC_READ_TRACK_WAIT;
    }
}

static void written_sector_done(UPD_Sector* sector)
{
    if (Rewind_previewing)
    {
        return;
    }

    sector->st1 = 0;
    sector->st2 = (op.code == CMD_WRITE_DELETED) ? ST2_CM : 0;
    if (sector->copies > 1 || sector->data_length < sector->size)
    {
        sector->data_length = sector->size;
    }
    sector->copies = 1;
    sector->copy_index = 0;
    UPD_disks[op.unit]->modified = true;
    Rewind_clear();
}

// Returns false if the command has finished, as the next one
static bool scanned_sector_done(const UPD_Sector* sector)
{
    if ((sector->st2 & ST2_DD) || op.crc_error)
    {
        op.st1 |= ST1_DE;
        op.st2 |= ST2_DD;
    }

    if (op.stop_after_sector)
    {
        op.r = (uint8_t)(op.r + op.dtl);
        finish(op.eot >= op.r ? ST0_IC_ABNORMAL : 0, 0, 0);
        return false;
    }

    bool satisfied = false;

    switch (op.code)
    {
        case CMD_SCAN_EQUAL:           satisfied = op.scan_comparison == 0; break;
        case CMD_SCAN_LOW_OR_EQUAL:    satisfied = op.scan_comparison <= 0; break;
        case CMD_SCAN_HIGH_OR_EQUAL:   satisfied = op.scan_comparison >= 0; break;
    }

    if (satisfied)
    {
        finish(0, 0, op.scan_comparison == 0 ? ST2_SH : 0);
        return false;
    }

    op.st2 |= ST2_SN;
    op.st2 &= ~ST2_SH;
    return true;
}

static bool read_sector_done(const UPD_Sector* sector)
{
    if ((sector->st2 & ST2_DD) || op.crc_error)
    {
        finish(ST0_IC_ABNORMAL, ST1_DE, ST2_DD);
        return false;
    }

    if (op.stop_after_sector)
    {
        // A sector with the "wrong" kind of data mark was read: abnormal only if more were wanted
        finish(op.eot > op.r ? ST0_IC_ABNORMAL : 0, 0, ST2_CM);
        return false;
    }

    return true;
}

static void sector_done(void)
{
    UPD_Sector* sector = op.sector;

    if (op.code == CMD_READ_TRACK)
    {
        read_track_sector_done(sector);
        return;
    }

    if (op.skipping)
    {
        advance_sector();
        return;
    }

    if (op.write)
    {
        written_sector_done(sector);
    }
    else if (op.scan ? !scanned_sector_done(sector) : !read_sector_done(sector))
    {
        return;
    }

    if (op.terminal_count)
    {
        if (op.r >= op.eot)
        {
            op.c++;
            op.r = 1;
        }
        else
        {
            op.r++;
        }

        finish(0, 0, 0);
        return;
    }

    advance_sector();
}
#pragma endregion

#pragma region Execution of the commands
static bool cpu_late(void)
{
    return ++op.stall >= UPD_TIMEOUT_TICKS;
}

static void transfer_tick(void)
{
    UPD_Sector* sector = op.sector;

    if (op.index >= op.length)
    {
        if (!op.from_cpu && drq)
        {
            if (cpu_late())
            {
                finish(ST0_IC_ABNORMAL, ST1_OR, 0);
            }

            return;
        }

        op.stall = 0;
        drq = false;

        if (op.write && op.length < sector->size)
        {
            memset(sector->data + op.length, 0, sector->size - op.length);
        }

        // CRC, plus the part of the sector the CPU does not take (N = 0 / DTL)
        op.counter = 2 + (sector->size > op.length ? sector->size - op.length : 0);
        op.state = EXEC_AFTER_DATA;
        return;
    }

    if (drq)
    {
        if (cpu_late())
        {
            finish(ST0_IC_ABNORMAL, ST1_OR, 0);
        }

        return;
    }

    op.stall = 0;

    if (!op.from_cpu)
    {
        uint8_t byte = sector->data[op.data_offset + op.index];
        const uint32_t offset = op.index + 1;

        // Speedlock hack: the weak sectors of the protection are not in the images
        if (speedlock > 0 && (sector->copies <= 1) && !(UPD_disks[op.unit] && UPD_disks[op.unit]->has_weak_sectors))
        {
            if (offset < 64 && byte != 0xe5)
            {
                speedlock = 2;
            }
            else if ((speedlock > 1 || offset < 64) && (offset % 29) == 0)
            {
                byte ^= (uint8_t)offset;
                op.crc_error = true;
            }
        }

        data_register = byte;
        op.index++;
        drq = true;
        return;
    }

    if (op.write)
    {
        // Before the first byte, as the sector is only complete after a while
        if (op.index == 0)
        {
            Rewind_clear();
        }

        // The command can have started before going back
        if (!Rewind_previewing)
        {
            sector->data[op.index] = data_register;
        }
    }
    else
    {
        const uint8_t disk_byte = sector->data[op.data_offset + op.index];

        if (op.scan_comparison == 0 && disk_byte != data_register)
        {
            op.scan_comparison = disk_byte < data_register ? -1 : 1;
        }
    }

    op.index++;
    drq = op.index < op.length;
}

static void execute_data_command(void)
{
    op.code = command[0] & 0x1f;
    op.mt = (command[0] & 0x80) != 0;
    op.mf = (command[0] & 0x40) != 0;
    op.sk = (command[0] & 0x20) != 0;
    op.unit = command[1] & UPD_UNIT_MASK;
    op.head = (command[1] >> 2) & 1;
    op.c = command[2];
    op.h = command[3];
    op.r = command[4];
    op.n = command[5];
    op.eot = command[6];
    op.dtl = command[8]; // command[7] is the length of gap 3 (GPL), not needed
    op.st1 = op.st2 = 0;
    op.terminal_count = false;
    op.track = NULL;
    op.sector = NULL;
    op.write = (op.code == CMD_WRITE_DATA || op.code == CMD_WRITE_DELETED);
    op.scan = (op.code == CMD_SCAN_EQUAL || op.code == CMD_SCAN_LOW_OR_EQUAL || op.code == CMD_SCAN_HIGH_OR_EQUAL);
    op.from_cpu = op.write || op.scan;

    if (!drive_ready(op.unit))
    {
        finish(ST0_IC_ABNORMAL | ST0_NR, 0, 0);
        return;
    }

    if (op.write && is_write_protected(UPD_disks[op.unit]))
    {
        finish(ST0_IC_ABNORMAL, ST1_NW, 0);
        return;
    }

    if (op.code == CMD_READ_DATA || op.code == CMD_READ_DELETED)
    {
        // Speedlock hack, same trigger as in Fuse: repeated reads of C=0 H=0 R=2 with R == EOT
        if (UPD_speedlock_hack)
        {
            const uint32_t this_sector = (uint32_t)((op.h & 1) + (op.c << 1) + (op.r << 8));

            if (op.r == op.eot && this_sector == 0x200)
            {
                if (this_sector == last_sector_read)
                {
                    speedlock++;
                }
                else
                {
                    speedlock = 0;
                    last_sector_read = this_sector;
                }
            }
            else
            {
                last_sector_read = 0;
                speedlock = 0;
            }
        }
    }

    drives[op.unit].head = op.head;

    // The DSK format only holds MFM tracks: with MF = 0 (FM) no address marks are found
    op.track = op.mf ? get_track(op.unit, op.head) : NULL;
    if (op.track)
    {
        layout_track(op.track);
    }

    led_on(op.unit);

    if (op.code == CMD_READ_TRACK)
    {
        op.read_track_sector = 0;
        start_exec(EXEC_WAIT_INDEX);
    }
    else
    {
        start_exec(EXEC_SEARCH);
    }
}

static void commit_format(void)
{
    UPD_Disk* disk = UPD_disks[op.unit];
    const uint8_t cylinder = drives[op.unit].cylinder;
    const int head = media_head(op.unit, op.head);

    // The command can have started before going back
    if (Rewind_previewing || cylinder >= UPD_MAX_TRACKS || head >= disk->side_count)
    {
        finish(ST0_IC_ABNORMAL, ST1_ND, 0);
        return;
    }

    UPD_Track* track = &disk->tracks[cylinder][head];
    const uint8_t n = command[2];
    const uint16_t size = UPD_sector_bytes(n);

    for (int i = 0; i < track->sector_count; i++)
    {
        free(track->sectors[i].data);
        track->sectors[i].data = NULL;
    }

    memset(track->sectors, 0, sizeof(track->sectors));
    track->sector_count = 0;
    track->layout_valid = false;

    for (int i = 0; i < op.format_sector_count; i++)
    {
        UPD_Sector* sector = &track->sectors[i];

        sector->data = (uint8_t*)malloc(size);
        if (sector->data == NULL)
        {
            finish(ST0_IC_ABNORMAL, ST1_ND, 0);
            return;
        }

        memset(sector->data, command[5], size);
        sector->c = op.format_ids[i][0];
        sector->h = op.format_ids[i][1];
        sector->r = op.format_ids[i][2];
        sector->n = op.format_ids[i][3];
        sector->size = size;
        sector->data_length = size;
        sector->copies = 1;
        track->sector_count = (uint8_t)(i + 1);
    }

    track->sector_size_n = n;
    track->gap3 = command[4];
    track->filler = command[5];

    if (cylinder >= disk->track_count)
    {
        disk->track_count = (uint8_t)(cylinder + 1);
    }

    disk->modified = true;
    Rewind_clear();

    if (op.format_sector_count)
    {
        op.c = op.format_ids[op.format_sector_count - 1][0];
        op.h = op.format_ids[op.format_sector_count - 1][1];
        op.r = op.format_ids[op.format_sector_count - 1][2];
        op.n = op.format_ids[op.format_sector_count - 1][3];
    }

    finish(0, 0, 0);
}

static void execute_format(void)
{
    op.code = CMD_FORMAT_TRACK;
    op.mf = (command[0] & 0x40) != 0;
    op.mt = op.sk = op.scan = op.write = false;
    op.from_cpu = true;
    op.unit = command[1] & UPD_UNIT_MASK;
    op.head = (command[1] >> 2) & 1;
    op.n = command[2];
    op.format_sector_count = command[3];
    op.c = op.h = op.r = 0;
    op.st1 = op.st2 = 0;
    op.terminal_count = false;
    op.track = NULL;
    op.sector = NULL;

    if (!drive_ready(op.unit))
    {
        finish(ST0_IC_ABNORMAL | ST0_NR, 0, 0);
        return;
    }

    if (is_write_protected(UPD_disks[op.unit]))
    {
        finish(ST0_IC_ABNORMAL, ST1_NW, 0);
        return;
    }

    if (op.format_sector_count > UPD_MAX_SECTORS || !op.mf)
    {
        finish(ST0_IC_ABNORMAL, ST1_ND, 0);
        return;
    }

    drives[op.unit].head = op.head;
    led_on(op.unit);
    start_exec(EXEC_WAIT_INDEX);
}

// Read Track and Format start at the index mark
static void start_track_at_index(void)
{
    if (op.code == CMD_READ_TRACK)
    {
        if (op.track == NULL)
        {
            finish(ST0_IC_ABNORMAL, ST1_MA | ST1_ND | ST1_EN, 0);
            return;
        }

        op.read_track_sector = 0;
        op.state = EXEC_READ_TRACK_WAIT;
    }
    else
    {
        op.format_sector_index = 0;
        op.counter = 16;
        op.state = EXEC_FORMAT_GAP;
    }
}

// Read Track: starts the transfer when the next sector of the track arrives
static void read_track_find_sector(void)
{
    if (drives[op.unit].pos == op.track->data_start[op.read_track_sector])
    {
        UPD_Sector* sector = &op.track->sectors[op.read_track_sector];

        op.sector = sector;
        led_sector(op.track, sector);

        // The ID of every sector is compared with the one in the command, but a difference only sets the
        // flags: unlike READ DATA the command does not search for a sector, it reads what is on the track.
        // These flags describe the sector being read, the ones of the previous sector are dropped.
        op.st1 &= (uint8_t)~(ST1_DE | ST1_MA | ST1_ND);

        if (sector->c != op.c || sector->h != op.h || sector->r != op.r)
        {
            op.st1 |= ST1_ND;
        }

        if (sector->c != op.c)
        {
            op.st2 |= (sector->c == 0xff) ? ST2_BC : ST2_WC;
        }

        if ((sector->st1 & ST1_DE) && !(sector->st2 & ST2_DD))
        {
            op.st1 |= ST1_DE | ST1_ND;
        }

        if (sector->st2 & ST2_MD)
        {
            finish(ST0_IC_ABNORMAL, 0, ST2_MD);
            return;
        }

        op.length = transfer_length(sector);
        op.index = 0;
        op.stall = 0;
        op.data_offset = (uint32_t)sector->copy_index * sector->size;
        op.skipping = false;
        op.stop_after_sector = false;
        op.crc_error = false;
        op.state = EXEC_TRANSFER;
    }
}

// Format: receives the 4 bytes of the ID of a sector from the CPU
static void receive_format_id(void)
{
    if (drq)
    {
        if (cpu_late())
        {
            finish(ST0_IC_ABNORMAL, ST1_OR, 0);
        }

        return;
    }

    op.stall = 0;
    op.format_ids[op.format_sector_index][op.index++] = data_register;

    if (op.index < 4)
    {
        drq = true;
    }
    else
    {
        op.counter = ID_TO_DATA_BYTES + UPD_sector_bytes(op.n) + 2 + command[4];
        op.state = EXEC_FORMAT_FILL;
    }
}

static void exec_tick(bool index)
{
    switch (op.state)
    {
        case EXEC_HEAD_LOAD:
        {
            if (op.counter > 0)
            {
                op.counter--;
            }

            if (op.counter == 0)
            {
                enter_state(op.first_state);
            }

            break;
        }

        case EXEC_SEARCH:
        {
            if (index && ++op.revolutions >= 2)
            {
                search_failed();
                return;
            }

            if (op.track)
            {
                const uint32_t pos = drives[op.unit].pos;

                for (int i = 0; i < op.track->sector_count; i++)
                {
                    if (op.track->id_end[i] == pos)
                    {
                        id_found(i);
                        break;
                    }
                }
            }

            break;
        }

        case EXEC_GAP:
        {
            if (--op.counter == 0)
            {
                op.state = EXEC_TRANSFER;
            }

            break;
        }

        case EXEC_TRANSFER:
            transfer_tick();
            break;

        case EXEC_AFTER_DATA:
        {
            if (--op.counter == 0)
            {
                sector_done();
            }

            break;
        }

        case EXEC_WAIT_INDEX:
        {
            if (index)
            {
                start_track_at_index();
            }

            break;
        }

        case EXEC_READ_TRACK_WAIT:
        {
            read_track_find_sector();
            break;
        }

        case EXEC_FORMAT_GAP:
        {
            if (--op.counter == 0)
            {
                op.index = 0;
                op.stall = 0;
                drq = true;
                UPD_sector = (uint8_t)(op.format_sector_index + 1);
                op.state = EXEC_FORMAT_ID;
            }

            break;
        }

        case EXEC_FORMAT_ID:
        {
            receive_format_id();
            break;
        }

        case EXEC_FORMAT_FILL:
        {
            if (--op.counter == 0)
            {
                if (++op.format_sector_index < op.format_sector_count)
                {
                    op.counter = 12 + 4;
                    op.state = EXEC_FORMAT_GAP;
                }
                else
                {
                    op.state = EXEC_FORMAT_END;
                }
            }

            break;
        }

        case EXEC_FORMAT_END:
        {
            if (index || op.format_sector_count == 0)
            {
                commit_format();
            }

            break;
        }
    }
}

static void byte_tick(void)
{
    bool index = false;

    for (int unit = 0; unit < 4; unit++)
    {
        Drive* drive = &drives[unit];

        update_ready(unit);
        seek_tick(unit);

        if (UPD_motor && UPD_disks[unit])
        {
            bool wrapped = false;

            if (++drive->pos >= drive_track_length(unit))
            {
                drive->pos = 0;
                wrapped = true;
            }

            if (phase == PHASE_EXECUTION && unit == op.unit)
            {
                index = wrapped;
            }
        }
    }

    if (phase == PHASE_EXECUTION)
    {
        exec_tick(index);
    }
    else
    {
        if (head_loaded && head_unload_counter > 0 && --head_unload_counter == 0)
        {
            head_loaded = false;
        }

        if (led_off_count > 0)
        {
            led_off_count--;
        }
        else
        {
            UPD_led = 0;
        }
    }
}
#pragma endregion

#pragma region Commands and ports
static int get_command_length(uint8_t first)
{
    switch (first & 0x1f)
    {
        case CMD_READ_TRACK:
        case CMD_WRITE_DATA:
        case CMD_READ_DATA:
        case CMD_WRITE_DELETED:
        case CMD_READ_DELETED:
        case CMD_SCAN_EQUAL:
        case CMD_SCAN_LOW_OR_EQUAL:
        case CMD_SCAN_HIGH_OR_EQUAL:
            return 9;
        case CMD_FORMAT_TRACK:
            return 6;
        case CMD_SPECIFY:
        case CMD_SEEK:
            return 3;
        case CMD_SENSE_DRIVE:
        case CMD_RECALIBRATE:
        case CMD_READ_ID:
            return 2;
        case CMD_SENSE_INTERRUPT:
        case CMD_VERSION:
        default:
            return 1;
    }
}

static void execute_read_id(void)
{
    op.code = CMD_READ_ID;
    op.mf = (command[0] & 0x40) != 0;
    op.mt = op.sk = op.scan = op.write = op.from_cpu = false;
    op.unit = command[1] & UPD_UNIT_MASK;
    op.head = (command[1] >> 2) & 1;
    op.st1 = op.st2 = 0;
    op.terminal_count = false;
    op.sector = NULL;

    if (!drive_ready(op.unit))
    {
        finish(ST0_IC_ABNORMAL | ST0_NR, 0, 0);
        return;
    }

    drives[op.unit].head = op.head;
    op.track = op.mf ? get_track(op.unit, op.head) : NULL;
    if (op.track)
    {
        layout_track(op.track);
    }

    led_on(op.unit);
    start_exec(EXEC_SEARCH);
}

static void execute_command(void)
{
    const uint8_t code = command[0] & 0x1f;

    switch (code)
    {
        case CMD_READ_TRACK:
        case CMD_WRITE_DATA:
        case CMD_READ_DATA:
        case CMD_WRITE_DELETED:
        case CMD_READ_DELETED:
        case CMD_SCAN_EQUAL:
        case CMD_SCAN_LOW_OR_EQUAL:
        case CMD_SCAN_HIGH_OR_EQUAL:
            execute_data_command();
            break;

        case CMD_FORMAT_TRACK:
            execute_format();
            break;

        case CMD_READ_ID:
            execute_read_id();
            break;

        case CMD_SPECIFY:
            specify(command[1], command[2]);
            phase = PHASE_IDLE;
            break;

        case CMD_SENSE_DRIVE:
        {
            const int unit = command[1] & UPD_UNIT_MASK;
            const int head = (command[1] >> 2) & 1;

            drives[unit].head = (uint8_t)head;
            result[0] = drive_st3(unit, head);
            begin_result(1, false);
            break;
        }

        case CMD_RECALIBRATE:
            start_seek(command[1] & UPD_UNIT_MASK, 0, true);
            phase = PHASE_IDLE;
            break;

        case CMD_SEEK:
            start_seek(command[1] & UPD_UNIT_MASK, command[2], false);
            phase = PHASE_IDLE;
            break;

        case CMD_SENSE_INTERRUPT:
        {
            for (int unit = 0; unit < 4; unit++)
            {
                if (drives[unit].interrupt_pending)
                {
                    drives[unit].interrupt_pending = false;
                    result[0] = drives[unit].interrupt_st0;
                    result[1] = drives[unit].present_cylinder;
                    begin_result(2, false);
                    return;
                }
            }

            result[0] = ST0_IC_INVALID;
            begin_result(1, false);
            break;
        }

        case CMD_VERSION:
            result[0] = 0x80;
            begin_result(1, false);
            break;

        default:
            result[0] = ST0_IC_INVALID;
            begin_result(1, false);
            break;
    }
}

static uint8_t read_status(void)
{
    uint8_t status = 0;

    switch (phase)
    {
        case PHASE_IDLE:
            status = MSR_RQM;
            break;

        case PHASE_COMMAND:
            status = MSR_RQM | MSR_CB;
            break;

        case PHASE_EXECUTION:
            status = MSR_CB;
            if (non_dma)
            {
                status |= MSR_EXM;
            }

            if (drq)
            {
                status |= MSR_RQM;
                if (!op.from_cpu)
                {
                    status |= MSR_DIO;
                }
            }
            break;

        case PHASE_RESULT:
            status = MSR_RQM | MSR_DIO | MSR_CB;
            break;
    }

    for (int unit = 0; unit < 4; unit++)
    {
        if (drives[unit].seek_kind != SEEK_NONE)
        {
            status |= (uint8_t)(1 << unit);
        }
    }

    return status;
}

static uint8_t read_data(void)
{
    if (phase == PHASE_EXECUTION)
    {
        if (drq && !op.from_cpu)
        {
            drq = false;
            return data_register;
        }
    }
    else if (phase == PHASE_RESULT)
    {
        const uint8_t value = result[result_index++];

        interrupt_result = false;

        if (result_index >= result_length)
        {
            phase = PHASE_IDLE;
        }

        return value;
    }

    return 0xff;
}

static void write_data(uint8_t value)
{
    switch (phase)
    {
        case PHASE_IDLE:
            command[0] = value;
            command_length = get_command_length(value);
            command_index = 1;
            phase = PHASE_COMMAND;
            if (command_length == 1)
            {
                execute_command();
            }
            break;

        case PHASE_COMMAND:
            command[command_index++] = value;
            if (command_index >= command_length)
            {
                execute_command();
            }
            break;

        case PHASE_EXECUTION:
            if (drq && op.from_cpu)
            {
                data_register = value;
                drq = false;
            }
            break;

        default:
            break;
    }
}
#pragma endregion

#pragma region Clock and state
static void advance(int64_t tacts)
{
    tact_counter += (uint32_t)tacts;

    while (tact_counter >= UPD_BYTE_TACTS)
    {
        tact_counter -= UPD_BYTE_TACTS;
        byte_tick();
    }
}

static void sync_to_source(void)
{
    const int64_t now = ULA_tacts;
    const int64_t elapsed = now - last_sync;

    last_sync = now;

    if (elapsed > 0 && elapsed <= UPD_MAX_JUMP_TACTS)
    {
        advance(elapsed);
    }
}

void UPD_set_motor(bool on)
{
    UPD_motor = on;
}

void UPD_tact(void)
{
    sync_to_source();
}

void UPD_reset(void)
{
    UPD_drive = 0;
    UPD_led = 0;
    UPD_track = 0;
    UPD_side = 0;
    UPD_sector = 0;
    UPD_motor = false;
    UPD_speedlock_hack = true;

    led_off_count = 0;

    phase = PHASE_IDLE;
    memset(&op, 0, sizeof(op));
    drq = false;
    data_register = 0;
    interrupt_result = false;
    command_index = command_length = 0;
    result_index = result_length = 0;

    // The ROM sends this command only once, when it starts. A snapshot doesn't store it, so without these values the
    // head would move slower than what the software expects.
    specify(UPD_PLUS3_SPECIFY_1, UPD_PLUS3_SPECIFY_2);

    head_loaded = false;
    head_unload_counter = 0;
    last_sector_read = 0;
    speedlock = 0;

    for (int i = 0; i < 4; i++)
    {
        Drive* drive = &drives[i];

        drive->present_cylinder = drive->new_cylinder = drive->recalibrate_start = 0;
        drive->seek_kind = SEEK_NONE;
        drive->pending_kind = SEEK_NONE;
        drive->pending_target = 0;
        drive->counter = 0;
        drive->interrupt_pending = false;
        drive->interrupt_st0 = 0;
    }

    last_sync = ULA_tacts;
}

void* UPD_get_state(void)
{
    uint8_t* saved = Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID ? malloc(State_parts_size(STATE_PARTS, STATE_PART_COUNT)) : NULL;
    if (saved != NULL)
    {
        State_parts_get(STATE_PARTS, STATE_PART_COUNT, saved);
    }
    return saved;
}

void UPD_set_state(const void* saved)
{
    if (saved != NULL)
    {
        State_parts_set(STATE_PARTS, STATE_PART_COUNT, saved);
    }
}

void UPD_clean_up(void)
{
    for (int i = 0; i < 4; i++)
    {
        UPD_eject_disk((uint8_t)i);
    }
}
#pragma endregion

#pragma region Inserting, saving and ejecting disks
static void put_disk(int unit, UPD_Disk* disk)
{
    UPD_disks[unit] = disk;
    Rewind_clear();
    drives[unit].flipped = false;
    jitter_position(unit, UPD_LOAD_FACT);
}

bool UPD_insert_disk(int unit, const char* file_name)
{
    if (unit >= 4 || file_name == NULL)
    {
        return false;
    }

    UPD_eject_disk(unit);

    UPD_Disk* disk = UPD_read_dsk(file_name);
    if (disk == NULL)
    {
        return false;
    }

    put_disk(unit, disk);
    return true;
}

bool UPD_insert_empty_disk(int unit)
{
    if (unit >= 4)
    {
        return false;
    }

    UPD_eject_disk(unit);

    UPD_Disk* disk = UPD_create_empty_disk();
    if (disk == NULL)
    {
        return false;
    }

    put_disk(unit, disk);
    return true;
}

void UPD_eject_disk(int unit)
{
    if (unit >= 4 || UPD_disks[unit] == NULL)
    {
        return;
    }

    // Abort a running command on this drive, as the disk is gone
    if (phase == PHASE_EXECUTION && op.unit == unit)
    {
        op.track = NULL;
        op.sector = NULL;
        finish(ST0_IC_ABNORMAL | ST0_NR, 0, 0);
    }

    UPD_free_disk(UPD_disks[unit]);
    UPD_disks[unit] = NULL;
    Rewind_clear();
    drives[unit].ready = drives[unit].ready_target = false;
    drives[unit].flipped = false;
}

bool UPD_save_disk(int unit, const char* file_name)
{
    return unit < 4 && UPD_disks[unit] != NULL && file_name != NULL && UPD_write_dsk(UPD_disks[unit], file_name);
}
#pragma endregion

#pragma region Ports
uint8_t UPD_io_read(uint16_t port)
{
    sync_to_source();

    switch (port & PLUS3_DOS_PORT_MASK)
    {
        case PLUS3_DOS_PORT_STATUS:
            return read_status();
        case PLUS3_DOS_PORT_DATA:
            return read_data();
    }

    return 0xff;
}

void UPD_io_write(uint16_t port, uint8_t value)
{
    sync_to_source();

    switch (port & PLUS3_DOS_PORT_MASK)
    {
        case PLUS3_DOS_PORT_MOTOR:
            UPD_set_motor((value & PORT_1FFD_MOTOR) != 0);
            break;
        case PLUS3_DOS_PORT_DATA:
            write_data(value);
            break;
    }
}
#pragma endregion
