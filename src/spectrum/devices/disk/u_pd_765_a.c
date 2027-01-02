#include "u_pd_765_a.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "ula.h"
#include "rzx.h"
#include "rewind.h"
#include "state_parts.h"
#include "models.h"
#include "str.h"
#include "paths.h"
#include "file.h"
#include "random.h"
#include "bytes.h"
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
#define UPD_MAX_JUMP_TACTS         (10 * 3547000LL)
#define UPD_MAX_FILE_SIZE          (64 * 1024 * 1024)

// The format of the +3: 180 KB
#define EMPTY_DISK_TRACKS          40
#define EMPTY_DISK_SECTORS         9
#define EMPTY_DISK_SIZE_N          2       // 512 bytes
#define EMPTY_DISK_GAP3            0x52
#define EMPTY_DISK_FILLER          0xe5

// Parameters of the SPECIFY command sent by the +3 ROM: step rate of 12 ms, head unload 480 ms, head load 4 ms, no DMA
#define UPD_PLUS3_SPECIFY_1        0xaf
#define UPD_PLUS3_SPECIFY_2        0x03

#define UPD_LOAD_FACT              2
#define UPD_HEAD_FACT              16
#define UPD_STEP_FACT              34

#define MSR_RQM                    0x80
#define MSR_DIO                    0x40
#define MSR_EXM                    0x20
#define MSR_CB                     0x10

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
    PH_IDLE = 0,
    PH_COMMAND,
    PH_EXEC,
    PH_RESULT
} Phase;

// Step of the execution phase, advanced by exec_tick
typedef enum
{
    EX_NONE = 0,
    EX_SEARCH,
    EX_GAP,
    EX_XFER,
    EX_POST,
    EX_WAIT_INDEX,
    EX_RT_WAIT,
    EX_FMT_GAP,
    EX_FMT_ID,
    EX_FMT_FILL,
    EX_FMT_END,
    EX_HEAD_LOAD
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
    uint8_t cyl;
    uint8_t heads;
    uint8_t max_cyl;
    bool flipped;
    bool ready;
    bool ready_target;
    uint32_t ready_counter;
    uint32_t pos;
    uint8_t head;
    uint8_t pcn;
    uint8_t ncn;
    uint8_t rec;
    SeekKind seek_kind;
    SeekKind pending_kind;     // Command received while the head was moving
    uint8_t pending_target;
    uint32_t counter;
    bool int_pending;
    uint8_t int_st0;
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
    { .heads = 2, .max_cyl = 83 }, { .heads = 2, .max_cyl = 83 },
    { .heads = 2, .max_cyl = 83 }, { .heads = 2, .max_cyl = 83 }
};

static Phase phase;
static uint8_t cmd[9];
static int cmd_index;
static int cmd_length;
static uint8_t result[7];
static int result_length;
static int result_index;

static bool drq;
static uint8_t data_reg;
static bool int_result;

static int stp_ms;
static int hut_ms;
static int hld_ms;
static bool non_dma;

static bool head_loaded;
static uint32_t head_unload_counter;

static int speedlock;
static uint32_t last_sector_read;

static uint32_t tact_counter;
static int64_t last_sync;
static int led_off_count;

static struct
{
    ExecState state;
    ExecState first;
    uint8_t code;
    bool mt, mf, sk;
    bool write_dir;
    bool write;
    bool scan;
    uint8_t unit, head;
    uint8_t c, h, r, n, eot, dtl;
    uint8_t st1, st2;
    int revs;
    bool wc, bc;
    UPD_Track* trk;
    UPD_Sector* sec;
    uint32_t base;
    uint32_t len;
    uint32_t idx;
    uint32_t counter;
    uint32_t stall;
    bool skipping;
    bool cm_stop;
    bool crc_bad;
    bool tc;
    int scan_cmp;
    int rt_index;
    uint8_t fmt_sc;
    int fmt_i;
    uint8_t fmt_ids[UPD_MAX_SECTORS][4];
} op;

// Every variable of the controller, for UPD_get_state. The pointers of op are to the disk
static const State_Part STATE_PARTS[] =
{
    STATE_PART(drives),
    STATE_PART(phase),
    STATE_PART(cmd),
    STATE_PART(cmd_index),
    STATE_PART(cmd_length),
    STATE_PART(result),
    STATE_PART(result_length),
    STATE_PART(result_index),
    STATE_PART(drq),
    STATE_PART(data_reg),
    STATE_PART(int_result),
    STATE_PART(stp_ms),
    STATE_PART(hut_ms),
    STATE_PART(hld_ms),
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
static uint16_t sector_bytes(uint8_t n)
{
    return (uint16_t)(128u << (n > 8 ? 8 : n));
}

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
    return disk && disk->track_count > drives[unit].max_cyl + UPD_UNREADABLE_THRESHOLD;
}

static inline int media_head(int unit, int head)
{
    const Drive* d = &drives[unit];
    const int h = d->heads == 1 ? 0 : head;
    return d->flipped ? 1 - h : h;
}

static UPD_Track* get_track(int unit, int head)
{
    UPD_Disk* disk = UPD_disks[unit];

    if (disk == NULL || unreadable(unit))
    {
        return NULL;
    }

    const int h = media_head(unit, head);

    if (drives[unit].cyl >= disk->track_count || h >= disk->side_count)
    {
        return NULL;
    }

    UPD_Track* t = &disk->tracks[drives[unit].cyl][h];
    return t->sector_count ? t : NULL;
}

static void layout_track(UPD_Track* t)
{
    if (t->layout_valid)
    {
        return;
    }

    uint32_t pos = GAP4A_IAM_GAP1;

    for (int i = 0; i < t->sector_count; i++)
    {
        pos += ID_FIELD_BYTES;
        t->id_end[i] = pos;
        pos += ID_TO_DATA_BYTES;
        t->data_start[i] = pos;
        pos += t->sectors[i].size + 2 + t->gap3;
    }

    t->length = pos > UPD_TRACK_BYTES ? pos : UPD_TRACK_BYTES;
    t->layout_valid = true;
}

static uint32_t drive_track_length(int unit)
{
    UPD_Track* t = get_track(unit, drives[unit].head);

    if (t == NULL)
    {
        return UPD_TRACK_BYTES;
    }

    layout_track(t);
    return t->length;
}

static void jitter_position(int unit, int fact)
{
    Drive* d = &drives[unit];
    const int64_t len = drive_track_length(unit);
    const int64_t delta = len / fact + len * ((Random_next() % 10) + (Random_next() % 10) - 9) / fact / 100;

    d->pos = (uint32_t)((((int64_t)d->pos + delta) % len + len) % len);
}

static inline uint32_t step_ticks(void)
{
    return ms_to_ticks(stp_ms);
}

// The times are doubled because the controller of the +3 runs at 4 MHz: the ones in the datasheet are for 8 MHz
static void specify(uint8_t parameter_1, uint8_t parameter_2)
{
    const int hut = parameter_1 & 0x0f;
    const int hld = parameter_2 & 0xfe;

    stp_ms = (16 - (parameter_1 >> 4)) * 2;
    hut_ms = (hut ? hut << 4 : 128) * 2;
    hld_ms = (hld ? hld : 256) * 2;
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
    UPD_track = drives[unit].cyl;
    UPD_side = (uint8_t)media_head(unit, op.head);
    UPD_sector = (op.trk != NULL && op.trk->sector_count) ? 1 : 0;
    led_off_count = UPD_LED_TIME;
}

// While a recording plays nothing is written: it would change the disk that is inserted now, and again each time the playback goes back
static bool is_write_protected(const UPD_Disk* disk)
{
    return disk->write_protect || Rzx_playing || Rewind_previewing;
}

static uint8_t drive_st3(int unit, int head)
{
    const Drive* d = &drives[unit];
    uint8_t st3 = (uint8_t)((head << 2) | unit);

    if (UPD_disks[unit] && is_write_protected(UPD_disks[unit]))
    {
        st3 |= ST3_WP;
    }

    if (d->ready)
    {
        st3 |= ST3_RY;
    }

    if (d->cyl == 0)
    {
        st3 |= ST3_T0;
    }

    return st3;
}
#pragma endregion

#pragma region Results and interrupts
static void update_ready(int unit)
{
    Drive* d = &drives[unit];

    if (UPD_disks[unit] == NULL)
    {
        d->ready = d->ready_target = false;
        return;
    }

    const bool target = UPD_motor;

    if (target != d->ready_target)
    {
        d->ready_target = target;
        d->ready_counter = target ? UPD_SPIN_UP_TICKS : UPD_SPIN_DOWN_TICKS;
    }

    if (d->ready != d->ready_target)
    {
        if (d->ready_counter > 0)
        {
            d->ready_counter--;
        }

        if (d->ready_counter == 0)
        {
            d->ready = d->ready_target;
        }
    }
}

static void begin_result(int length, bool interrupt)
{
    phase = PH_RESULT;
    op.state = EX_NONE;
    drq = false;
    result_length = length;
    result_index = 0;
    int_result = interrupt;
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
        head_unload_counter = ms_to_ticks(hut_ms);
    }

    begin_result(7, true);
}
#pragma endregion

#pragma region Seeks
static void start_seek(int unit, uint8_t target, bool recalibrate);

static void seek_done(int unit, uint8_t st0)
{
    Drive* d = &drives[unit];

    d->seek_kind = SEEK_NONE;

    if (d->pending_kind != SEEK_NONE)
    {
        const SeekKind kind = d->pending_kind;
        const uint8_t target = d->pending_target;

        d->pending_kind = SEEK_NONE;
        start_seek(unit, target, kind == SEEK_RECALIBRATE);
        return;
    }

    d->int_st0 = st0;
    d->int_pending = true;
}

static void seek_eval(int unit)
{
    Drive* d = &drives[unit];
    const bool tr00 = d->cyl == 0;

    if (d->pcn == d->ncn && d->seek_kind == SEEK_RECALIBRATE && !tr00)
    {
        // recalibrate failed: no TR00 after 77 steps
        seek_done(unit, (uint8_t)(ST0_IC_ABNORMAL | ST0_SE | ST0_EC | unit));
    }
    else if (d->pcn == d->ncn || (d->seek_kind == SEEK_RECALIBRATE && tr00))
    {
        if (d->seek_kind == SEEK_RECALIBRATE)
        {
            d->pcn = 0;
        }

        seek_done(unit, (uint8_t)(ST0_SE | unit));
    }
    else if (!d->ready)
    {
        if (d->seek_kind == SEEK_RECALIBRATE)
        {
            d->pcn = (uint8_t)(d->rec - (UPD_RECALIBRATE_STEPS - d->pcn));
        }

        seek_done(unit, (uint8_t)(ST0_IC_READY | ST0_SE | ST0_NR | unit));
    }
    else
    {
        const bool out = d->pcn > d->ncn;

        // the head stops at the end stops, the PCN keeps counting
        if (out)
        {
            if (d->cyl > 0)
            {
                d->cyl--;
                Floppy_sound_step();
            }
        }
        else if (d->cyl + 1 < d->max_cyl)
        {
            d->cyl++;
            Floppy_sound_step();
        }

        d->pcn = (uint8_t)(d->pcn + (out ? -1 : 1));
        jitter_position(unit, UPD_STEP_FACT);
        d->counter = step_ticks();
    }
}

static void seek_tick(int unit)
{
    Drive* d = &drives[unit];

    if (d->seek_kind == SEEK_NONE)
    {
        return;
    }

    if (d->counter > 1)
    {
        d->counter--;
        return;
    }

    seek_eval(unit);
}

static void start_seek(int unit, uint8_t target, bool recalibrate)
{
    Drive* d = &drives[unit];

    if (d->seek_kind != SEEK_NONE)
    {
        d->pending_kind = recalibrate ? SEEK_RECALIBRATE : SEEK_SEEK;
        d->pending_target = target;
        return;
    }

    d->int_pending = false;

    if (recalibrate)
    {
        d->rec = d->pcn;
        d->pcn = UPD_RECALIBRATE_STEPS;
        d->ncn = 0;
        d->seek_kind = SEEK_RECALIBRATE;
    }
    else
    {
        d->ncn = target;
        d->seek_kind = SEEK_SEEK;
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

    if (op.code != CMD_READ_ID && op.trk != NULL)
    {
        if (op.bc)
        {
            st2 |= ST2_BC;
        }
        else if (op.wc)
        {
            st2 |= ST2_WC;
        }
    }

    finish(ST0_IC_ABNORMAL, st1, st2);
}

static void start_search(void)
{
    op.revs = 0;
    op.wc = op.bc = false;
    op.state = EX_SEARCH;
}

static void enter_state(ExecState state)
{
    if (state == EX_SEARCH)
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
    phase = PH_EXEC;
    drq = false;
    op.stall = 0;
    op.first = first;

    if (!head_loaded)
    {
        head_loaded = true;
        head_unload_counter = 0;
        op.counter = ms_to_ticks(hld_ms);
        op.state = EX_HEAD_LOAD;
        jitter_position(op.unit, UPD_HEAD_FACT);
    }
    else
    {
        enter_state(first);
    }
}

static uint32_t transfer_length(const UPD_Sector* s)
{
    if (op.n == 0)
    {
        return op.dtl > s->size ? s->size : op.dtl;
    }

    return s->size;
}

static void begin_sector(UPD_Sector* s)
{
    op.sec = s;
    led_sector(op.trk, s);
    op.skipping = false;
    op.cm_stop = false;
    op.crc_bad = false;
    op.idx = 0;
    op.stall = 0;
    op.scan_cmp = 0;
    op.len = transfer_length(s);

    if (s->st2 & ST2_MD)
    {
        // no data address mark
        finish(ST0_IC_ABNORMAL, 0, ST2_MD);
        return;
    }

    if (!op.write)
    {
        const bool deleted = (s->st2 & ST2_CM) != 0;
        const bool want_deleted = (op.code == CMD_READ_DELETED);

        if (deleted != want_deleted)
        {
            op.st2 |= ST2_CM;

            if (op.sk)
            {
                op.skipping = true;
                op.counter = ID_TO_DATA_BYTES + s->size + 2;
                op.state = EX_POST;
                return;
            }

            op.cm_stop = true;
        }

        op.base = (uint32_t)s->copy_index * s->size;

        if (s->copies > 1)
        {
            s->copy_index = (uint8_t)((s->copy_index + 1) % s->copies);
        }
    }
    else
    {
        op.base = 0;
        drq = true;
    }

    if (op.scan)
    {
        drq = true;
    }

    op.counter = ID_TO_DATA_BYTES;
    op.state = EX_GAP;
}

static void id_found(int i)
{
    UPD_Track* t = op.trk;
    UPD_Sector* s = &t->sectors[i];
    const bool id_crc_error = (s->st1 & ST1_DE) && !(s->st2 & ST2_DD);

    if (op.code == CMD_READ_ID)
    {
        led_sector(t, s);
        op.c = s->c;
        op.h = s->h;
        op.r = s->r;
        op.n = s->n;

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

    if (s->c != op.c || s->h != op.h || s->r != op.r || s->n != op.n)
    {
        if (s->r == op.r && s->c != op.c)
        {
            op.wc = true;

            if (s->c == 0xff)
            {
                op.bc = true;
            }
        }

        return;
    }

    if (id_crc_error)
    {
        return;
    }

    begin_sector(s);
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
            op.trk = op.mf ? get_track(op.unit, 1) : NULL;
            if (op.trk)
            {
                layout_track(op.trk);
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

static void read_track_sector_done(const UPD_Sector* s)
{
    // A data CRC error is reported but does not stop the command
    if ((s->st2 & ST2_DD) || op.crc_bad)
    {
        op.st1 |= ST1_DE;
        op.st2 |= ST2_DD;
    }

    // The expected R advances with every sector read; EOT counts the sectors left. The sectors are taken
    // in the order they pass under the head, going round the track as many times as needed.
    op.r++;
    op.eot--;
    op.rt_index = (op.rt_index + 1) % op.trk->sector_count;

    if (op.tc || op.eot == 0)
    {
        finish(0, 0, 0);
    }
    else
    {
        op.state = EX_RT_WAIT;
    }
}

static void written_sector_done(UPD_Sector* s)
{
    if (Rewind_previewing)
    {
        return;
    }

    s->st1 = 0;
    s->st2 = (op.code == CMD_WRITE_DELETED) ? ST2_CM : 0;
    if (s->copies > 1 || s->data_length < s->size)
    {
        s->data_length = s->size;
    }
    s->copies = 1;
    s->copy_index = 0;
    UPD_disks[op.unit]->modified = true;
    Rewind_clear();
}

// Returns false if the command has finished, as the next one
static bool scanned_sector_done(const UPD_Sector* s)
{
    if ((s->st2 & ST2_DD) || op.crc_bad)
    {
        op.st1 |= ST1_DE;
        op.st2 |= ST2_DD;
    }

    if (op.cm_stop)
    {
        op.r = (uint8_t)(op.r + op.dtl);
        finish(op.eot >= op.r ? ST0_IC_ABNORMAL : 0, 0, 0);
        return false;
    }

    bool satisfied = false;

    switch (op.code)
    {
        case CMD_SCAN_EQUAL:           satisfied = op.scan_cmp == 0; break;
        case CMD_SCAN_LOW_OR_EQUAL:    satisfied = op.scan_cmp <= 0; break;
        case CMD_SCAN_HIGH_OR_EQUAL:   satisfied = op.scan_cmp >= 0; break;
    }

    if (satisfied)
    {
        finish(0, 0, op.scan_cmp == 0 ? ST2_SH : 0);
        return false;
    }

    op.st2 |= ST2_SN;
    op.st2 &= ~ST2_SH;
    return true;
}

static bool read_sector_done(const UPD_Sector* s)
{
    if ((s->st2 & ST2_DD) || op.crc_bad)
    {
        finish(ST0_IC_ABNORMAL, ST1_DE, ST2_DD);
        return false;
    }

    if (op.cm_stop)
    {
        // a sector with the "wrong" kind of data mark was read: abnormal only if more were wanted
        finish(op.eot > op.r ? ST0_IC_ABNORMAL : 0, 0, ST2_CM);
        return false;
    }

    return true;
}

static void sector_done(void)
{
    UPD_Sector* s = op.sec;

    if (op.code == CMD_READ_TRACK)
    {
        read_track_sector_done(s);
        return;
    }

    if (op.skipping)
    {
        advance_sector();
        return;
    }

    if (op.write)
    {
        written_sector_done(s);
    }
    else if (op.scan ? !scanned_sector_done(s) : !read_sector_done(s))
    {
        return;
    }

    if (op.tc)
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

static void xfer_tick(void)
{
    UPD_Sector* s = op.sec;

    if (op.idx >= op.len)
    {
        if (!op.write_dir && drq)
        {
            if (cpu_late())
            {
                finish(ST0_IC_ABNORMAL, ST1_OR, 0);
            }

            return;
        }

        op.stall = 0;
        drq = false;

        if (op.write && op.len < s->size)
        {
            memset(s->data + op.len, 0, s->size - op.len);
        }

        // CRC, plus the part of the sector the CPU does not take (N = 0 / DTL)
        op.counter = 2 + (s->size > op.len ? s->size - op.len : 0);
        op.state = EX_POST;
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

    if (!op.write_dir)
    {
        uint8_t byte = s->data[op.base + op.idx];
        const uint32_t offset = op.idx + 1;

        // Speedlock hack: the weak sectors of the protection are not in the images
        if (speedlock > 0 && (s->copies <= 1) && !(UPD_disks[op.unit] && UPD_disks[op.unit]->have_weak))
        {
            if (offset < 64 && byte != 0xe5)
            {
                speedlock = 2;
            }
            else if ((speedlock > 1 || offset < 64) && (offset % 29) == 0)
            {
                byte ^= (uint8_t)offset;
                op.crc_bad = true;
            }
        }

        data_reg = byte;
        op.idx++;
        drq = true;
        return;
    }

    if (op.write)
    {
        // Before the first byte, as the sector is only complete after a while
        if (op.idx == 0)
        {
            Rewind_clear();
        }

        // The command can have started before going back
        if (!Rewind_previewing)
        {
            s->data[op.idx] = data_reg;
        }
    }
    else
    {
        const uint8_t disk_byte = s->data[op.base + op.idx];

        if (op.scan_cmp == 0 && disk_byte != data_reg)
        {
            op.scan_cmp = disk_byte < data_reg ? -1 : 1;
        }
    }

    op.idx++;
    drq = op.idx < op.len;
}

static void execute_data_command(void)
{
    op.code = cmd[0] & 0x1f;
    op.mt = (cmd[0] & 0x80) != 0;
    op.mf = (cmd[0] & 0x40) != 0;
    op.sk = (cmd[0] & 0x20) != 0;
    op.unit = cmd[1] & UPD_UNIT_MASK;
    op.head = (cmd[1] >> 2) & 1;
    op.c = cmd[2];
    op.h = cmd[3];
    op.r = cmd[4];
    op.n = cmd[5];
    op.eot = cmd[6];
    op.dtl = cmd[8]; // cmd[7] is the length of gap 3 (GPL), not needed
    op.st1 = op.st2 = 0;
    op.tc = false;
    op.trk = NULL;
    op.sec = NULL;
    op.write = (op.code == CMD_WRITE_DATA || op.code == CMD_WRITE_DELETED);
    op.scan = (op.code == CMD_SCAN_EQUAL || op.code == CMD_SCAN_LOW_OR_EQUAL || op.code == CMD_SCAN_HIGH_OR_EQUAL);
    op.write_dir = op.write || op.scan;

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
            const uint32_t u = (uint32_t)((op.h & 1) + (op.c << 1) + (op.r << 8));

            if (op.r == op.eot && u == 0x200)
            {
                if (u == last_sector_read)
                {
                    speedlock++;
                }
                else
                {
                    speedlock = 0;
                    last_sector_read = u;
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
    op.trk = op.mf ? get_track(op.unit, op.head) : NULL;
    if (op.trk)
    {
        layout_track(op.trk);
    }

    led_on(op.unit);

    if (op.code == CMD_READ_TRACK)
    {
        op.rt_index = 0;
        start_exec(EX_WAIT_INDEX);
    }
    else
    {
        start_exec(EX_SEARCH);
    }
}

static void commit_format(void)
{
    UPD_Disk* disk = UPD_disks[op.unit];
    const uint8_t cyl = drives[op.unit].cyl;
    const int head = media_head(op.unit, op.head);

    // The command can have started before going back
    if (Rewind_previewing || cyl >= UPD_MAX_TRACKS || head >= disk->side_count)
    {
        finish(ST0_IC_ABNORMAL, ST1_ND, 0);
        return;
    }

    UPD_Track* t = &disk->tracks[cyl][head];
    const uint8_t n = cmd[2];
    const uint16_t size = sector_bytes(n);

    for (int i = 0; i < t->sector_count; i++)
    {
        free(t->sectors[i].data);
        t->sectors[i].data = NULL;
    }

    memset(t->sectors, 0, sizeof(t->sectors));
    t->sector_count = 0;
    t->layout_valid = false;

    for (int i = 0; i < op.fmt_sc; i++)
    {
        UPD_Sector* s = &t->sectors[i];

        s->data = (uint8_t*)malloc(size);
        if (s->data == NULL)
        {
            finish(ST0_IC_ABNORMAL, ST1_ND, 0);
            return;
        }

        memset(s->data, cmd[5], size);
        s->c = op.fmt_ids[i][0];
        s->h = op.fmt_ids[i][1];
        s->r = op.fmt_ids[i][2];
        s->n = op.fmt_ids[i][3];
        s->size = size;
        s->data_length = size;
        s->copies = 1;
        t->sector_count = (uint8_t)(i + 1);
    }

    t->sector_size_n = n;
    t->gap3 = cmd[4];
    t->filler = cmd[5];

    if (cyl >= disk->track_count)
    {
        disk->track_count = (uint8_t)(cyl + 1);
    }

    disk->modified = true;
    Rewind_clear();

    if (op.fmt_sc)
    {
        op.c = op.fmt_ids[op.fmt_sc - 1][0];
        op.h = op.fmt_ids[op.fmt_sc - 1][1];
        op.r = op.fmt_ids[op.fmt_sc - 1][2];
        op.n = op.fmt_ids[op.fmt_sc - 1][3];
    }

    finish(0, 0, 0);
}

static void execute_format(void)
{
    op.code = CMD_FORMAT_TRACK;
    op.mf = (cmd[0] & 0x40) != 0;
    op.mt = op.sk = op.scan = op.write = false;
    op.write_dir = true;
    op.unit = cmd[1] & UPD_UNIT_MASK;
    op.head = (cmd[1] >> 2) & 1;
    op.n = cmd[2];
    op.fmt_sc = cmd[3];
    op.c = op.h = op.r = 0;
    op.st1 = op.st2 = 0;
    op.tc = false;
    op.trk = NULL;
    op.sec = NULL;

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

    if (op.fmt_sc > UPD_MAX_SECTORS || !op.mf)
    {
        finish(ST0_IC_ABNORMAL, ST1_ND, 0);
        return;
    }

    drives[op.unit].head = op.head;
    led_on(op.unit);
    start_exec(EX_WAIT_INDEX);
}

// Read Track and Format start at the index mark
static void start_track_at_index(void)
{
    if (op.code == CMD_READ_TRACK)
    {
        if (op.trk == NULL)
        {
            finish(ST0_IC_ABNORMAL, ST1_MA | ST1_ND | ST1_EN, 0);
            return;
        }

        op.rt_index = 0;
        op.state = EX_RT_WAIT;
    }
    else
    {
        op.fmt_i = 0;
        op.counter = 16;
        op.state = EX_FMT_GAP;
    }
}

// Read Track: starts the transfer when the next sector of the track arrives
static void read_track_find_sector(void)
{
    if (drives[op.unit].pos == op.trk->data_start[op.rt_index])
    {
        UPD_Sector* s = &op.trk->sectors[op.rt_index];

        op.sec = s;
        led_sector(op.trk, s);

        // The ID of every sector is compared with the one in the command, but a difference only sets the
        // flags: unlike READ DATA the command does not search for a sector, it reads what is on the track.
        // These flags describe the sector being read, the ones of the previous sector are dropped.
        op.st1 &= (uint8_t)~(ST1_DE | ST1_MA | ST1_ND);

        if (s->c != op.c || s->h != op.h || s->r != op.r)
        {
            op.st1 |= ST1_ND;
        }

        if (s->c != op.c)
        {
            op.st2 |= (s->c == 0xff) ? ST2_BC : ST2_WC;
        }

        if ((s->st1 & ST1_DE) && !(s->st2 & ST2_DD))
        {
            op.st1 |= ST1_DE | ST1_ND;
        }

        if (s->st2 & ST2_MD)
        {
            finish(ST0_IC_ABNORMAL, 0, ST2_MD);
            return;
        }

        op.len = transfer_length(s);
        op.idx = 0;
        op.stall = 0;
        op.base = (uint32_t)s->copy_index * s->size;
        op.skipping = false;
        op.cm_stop = false;
        op.crc_bad = false;
        op.state = EX_XFER;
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
    op.fmt_ids[op.fmt_i][op.idx++] = data_reg;

    if (op.idx < 4)
    {
        drq = true;
    }
    else
    {
        op.counter = ID_TO_DATA_BYTES + sector_bytes(op.n) + 2 + cmd[4];
        op.state = EX_FMT_FILL;
    }
}

static void exec_tick(bool index)
{
    switch (op.state)
    {
        case EX_HEAD_LOAD:
        {
            if (op.counter > 0)
            {
                op.counter--;
            }

            if (op.counter == 0)
            {
                enter_state(op.first);
            }

            break;
        }

        case EX_SEARCH:
        {
            if (index && ++op.revs >= 2)
            {
                search_failed();
                return;
            }

            if (op.trk)
            {
                const uint32_t pos = drives[op.unit].pos;

                for (int i = 0; i < op.trk->sector_count; i++)
                {
                    if (op.trk->id_end[i] == pos)
                    {
                        id_found(i);
                        break;
                    }
                }
            }

            break;
        }

        case EX_GAP:
        {
            if (--op.counter == 0)
            {
                op.state = EX_XFER;
            }

            break;
        }

        case EX_XFER:
            xfer_tick();
            break;

        case EX_POST:
        {
            if (--op.counter == 0)
            {
                sector_done();
            }

            break;
        }

        case EX_WAIT_INDEX:
        {
            if (index)
            {
                start_track_at_index();
            }

            break;
        }

        case EX_RT_WAIT:
        {
            read_track_find_sector();
            break;
        }

        case EX_FMT_GAP:
        {
            if (--op.counter == 0)
            {
                op.idx = 0;
                op.stall = 0;
                drq = true;
                UPD_sector = (uint8_t)(op.fmt_i + 1);
                op.state = EX_FMT_ID;
            }

            break;
        }

        case EX_FMT_ID:
        {
            receive_format_id();
            break;
        }

        case EX_FMT_FILL:
        {
            if (--op.counter == 0)
            {
                if (++op.fmt_i < op.fmt_sc)
                {
                    op.counter = 12 + 4;
                    op.state = EX_FMT_GAP;
                }
                else
                {
                    op.state = EX_FMT_END;
                }
            }

            break;
        }

        case EX_FMT_END:
        {
            if (index || op.fmt_sc == 0)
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

    for (int u = 0; u < 4; u++)
    {
        Drive* d = &drives[u];

        update_ready(u);
        seek_tick(u);

        if (UPD_motor && UPD_disks[u])
        {
            bool wrapped = false;

            if (++d->pos >= drive_track_length(u))
            {
                d->pos = 0;
                wrapped = true;
            }

            if (phase == PH_EXEC && u == op.unit)
            {
                index = wrapped;
            }
        }
    }

    if (phase == PH_EXEC)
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
static int command_length(uint8_t first)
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
    op.mf = (cmd[0] & 0x40) != 0;
    op.mt = op.sk = op.scan = op.write = op.write_dir = false;
    op.unit = cmd[1] & UPD_UNIT_MASK;
    op.head = (cmd[1] >> 2) & 1;
    op.st1 = op.st2 = 0;
    op.tc = false;
    op.sec = NULL;

    if (!drive_ready(op.unit))
    {
        finish(ST0_IC_ABNORMAL | ST0_NR, 0, 0);
        return;
    }

    drives[op.unit].head = op.head;
    op.trk = op.mf ? get_track(op.unit, op.head) : NULL;
    if (op.trk)
    {
        layout_track(op.trk);
    }

    led_on(op.unit);
    start_exec(EX_SEARCH);
}

static void execute_command(void)
{
    const uint8_t code = cmd[0] & 0x1f;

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
            specify(cmd[1], cmd[2]);
            phase = PH_IDLE;
            break;

        case CMD_SENSE_DRIVE:
        {
            const int unit = cmd[1] & UPD_UNIT_MASK;
            const int head = (cmd[1] >> 2) & 1;

            drives[unit].head = (uint8_t)head;
            result[0] = drive_st3(unit, head);
            begin_result(1, false);
            break;
        }

        case CMD_RECALIBRATE:
            start_seek(cmd[1] & UPD_UNIT_MASK, 0, true);
            phase = PH_IDLE;
            break;

        case CMD_SEEK:
            start_seek(cmd[1] & UPD_UNIT_MASK, cmd[2], false);
            phase = PH_IDLE;
            break;

        case CMD_SENSE_INTERRUPT:
        {
            for (int u = 0; u < 4; u++)
            {
                if (drives[u].int_pending)
                {
                    drives[u].int_pending = false;
                    result[0] = drives[u].int_st0;
                    result[1] = drives[u].pcn;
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
    uint8_t v = 0;

    switch (phase)
    {
        case PH_IDLE:
            v = MSR_RQM;
            break;

        case PH_COMMAND:
            v = MSR_RQM | MSR_CB;
            break;

        case PH_EXEC:
            v = MSR_CB;
            if (non_dma)
            {
                v |= MSR_EXM;
            }

            if (drq)
            {
                v |= MSR_RQM;
                if (!op.write_dir)
                {
                    v |= MSR_DIO;
                }
            }
            break;

        case PH_RESULT:
            v = MSR_RQM | MSR_DIO | MSR_CB;
            break;
    }

    for (int u = 0; u < 4; u++)
    {
        if (drives[u].seek_kind != SEEK_NONE)
        {
            v |= (uint8_t)(1 << u);
        }
    }

    return v;
}

static uint8_t read_data(void)
{
    if (phase == PH_EXEC)
    {
        if (drq && !op.write_dir)
        {
            drq = false;
            return data_reg;
        }
    }
    else if (phase == PH_RESULT)
    {
        const uint8_t v = result[result_index++];

        int_result = false;

        if (result_index >= result_length)
        {
            phase = PH_IDLE;
        }

        return v;
    }

    return 0xff;
}

static void write_data(uint8_t value)
{
    switch (phase)
    {
        case PH_IDLE:
            cmd[0] = value;
            cmd_length = command_length(value);
            cmd_index = 1;
            phase = PH_COMMAND;
            if (cmd_length == 1)
            {
                execute_command();
            }
            break;

        case PH_COMMAND:
            cmd[cmd_index++] = value;
            if (cmd_index >= cmd_length)
            {
                execute_command();
            }
            break;

        case PH_EXEC:
            if (drq && op.write_dir)
            {
                data_reg = value;
                drq = false;
            }
            break;

        default:
            break;
    }
}
#pragma endregion

#pragma region Reading a .dsk
static void free_track(UPD_Track* t)
{
    for (int i = 0; i < t->sector_count; i++)
    {
        free(t->sectors[i].data);
        t->sectors[i].data = NULL;
    }

    t->sector_count = 0;
}

static void free_disk(UPD_Disk* disk)
{
    for (int t = 0; t < UPD_MAX_TRACKS; t++)
    {
        for (int s = 0; s < UPD_MAX_SIDES; s++)
        {
            free_track(&disk->tracks[t][s]);
        }
    }

    free(disk->path);
    free(disk);
}

static bool parse_track(UPD_Track* tr, const uint8_t* b, size_t avail, bool extended)
{
    if (avail < 0x100 || memcmp(b, "Track-Info", 10) != 0)
    {
        return false;
    }

    const uint8_t count = b[0x15];
    if (count > UPD_MAX_SECTORS)
    {
        return false;
    }

    tr->sector_size_n = b[0x14];
    tr->gap3 = b[0x16];
    tr->filler = b[0x17];

    size_t pos = 0x100;

    for (int i = 0; i < count; i++)
    {
        const uint8_t* si = b + 0x18 + 8 * i;
        UPD_Sector* s = &tr->sectors[i];

        s->c = si[0];
        s->h = si[1];
        s->r = si[2];
        s->n = si[3];
        s->st1 = si[4];
        s->st2 = si[5];
        s->size = sector_bytes(s->n);

        const uint32_t actual = extended ? bytes_read16(si + 6) : sector_bytes(tr->sector_size_n);
        const uint32_t alloc = actual > s->size ? actual : s->size;

        s->data = (uint8_t*)calloc(alloc, 1);
        if (s->data == NULL)
        {
            return false;
        }

        tr->sector_count = (uint8_t)(i + 1);

        if (pos < avail)
        {
            const size_t available = avail - pos;
            memcpy(s->data, b + pos, actual < available ? actual : available);
        }

        pos += actual;
        s->data_length = actual;
        s->copies = (uint8_t)((actual >= 2u * s->size) ? (actual / s->size > 255 ? 255 : actual / s->size) : 1);
    }

    return true;
}

static bool parse_dsk(UPD_Disk* disk, const uint8_t* buf, size_t len)
{
    bool extended;

    if (len < 0x100)
    {
        return false;
    }

    if (memcmp(buf, "EXTENDED", 8) == 0)
    {
        extended = true;
    }
    else if (memcmp(buf, "MV - CPC", 8) == 0)
    {
        extended = false;
    }
    else
    {
        return false;
    }

    const int tracks = buf[0x30];
    const int sides = buf[0x31];

    if (tracks == 0 || tracks > UPD_MAX_TRACKS || sides == 0 || sides > UPD_MAX_SIDES)
    {
        return false;
    }

    const uint32_t standard_size = bytes_read16(buf + 0x32);

    if (!extended && standard_size < 0x100)
    {
        return false;
    }

    size_t offset = 0x100;

    for (int t = 0; t < tracks; t++)
    {
        for (int s = 0; s < sides; s++)
        {
            const uint32_t size = extended ? (uint32_t)buf[0x34 + t * sides + s] * 256 : standard_size;

            if (size == 0 || offset >= len)
            {
                continue;
            }

            const size_t avail = (len - offset) < size ? (len - offset) : size;

            if (!parse_track(&disk->tracks[t][s], buf + offset, avail, extended))
            {
                return false;
            }

            for (int i = 0; i < disk->tracks[t][s].sector_count; i++)
            {
                if (disk->tracks[t][s].sectors[i].copies > 1)
                {
                    disk->have_weak = true;
                }
            }

            offset += size;
        }
    }

    disk->track_count = (uint8_t)tracks;
    disk->side_count = (uint8_t)sides;
    disk->extended = extended;

    return true;
}

static bool can_save_standard(const UPD_Disk* disk, uint32_t* track_size)
{
    uint32_t common = 0;

    if (disk->extended)
    {
        return false;
    }

    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            const UPD_Track* tr = &disk->tracks[t][s];
            uint32_t total = 0;

            if (tr->sector_count == 0)
            {
                return false;
            }

            for (int i = 0; i < tr->sector_count; i++)
            {
                if (tr->sectors[i].data_length != sector_bytes(tr->sector_size_n))
                {
                    return false;
                }

                total += tr->sectors[i].data_length;
            }

            total = 0x100 + ((total + 255) / 256) * 256;

            if (common && total != common)
            {
                return false;
            }

            common = total;
        }
    }

    if (common == 0 || common > 0xffff)
    {
        return false;
    }

    *track_size = common;
    return true;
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

    phase = PH_IDLE;
    memset(&op, 0, sizeof(op));
    drq = false;
    data_reg = 0;
    int_result = false;
    cmd_index = cmd_length = 0;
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
        Drive* d = &drives[i];

        d->pcn = d->ncn = d->rec = 0;
        d->seek_kind = SEEK_NONE;
        d->pending_kind = SEEK_NONE;
        d->pending_target = 0;
        d->counter = 0;
        d->int_pending = false;
        d->int_st0 = 0;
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

// The size of each track in the extended format, with its header, or 0 if it has no sectors. Returns false if one is too big for it
static bool get_track_sizes(const UPD_Disk* disk, uint32_t track_size[UPD_MAX_TRACKS][UPD_MAX_SIDES])
{
    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            const UPD_Track* tr = &disk->tracks[t][s];
            uint32_t total = 0;

            track_size[t][s] = 0;

            if (tr->sector_count == 0)
            {
                continue;
            }

            for (int i = 0; i < tr->sector_count; i++)
            {
                if (tr->sectors[i].data_length > 0xffff)
                {
                    return false;
                }

                total += tr->sectors[i].data_length;
            }

            track_size[t][s] = 0x100 + ((total + 255) / 256) * 256;

            if (track_size[t][s] > 0xff00)
            {
                return false;
            }
        }
    }

    return true;
}

static void write_image_header(uint8_t* header, const UPD_Disk* disk, uint32_t track_size[UPD_MAX_TRACKS][UPD_MAX_SIDES], bool standard,
    uint32_t standard_size)
{
    if (standard)
    {
        memcpy(header, "MV - CPCEMU Disk-File\r\nDisk-Info\r\n", 34);
        bytes_write16(header + 0x32, standard_size);
    }
    else
    {
        memcpy(header, "EXTENDED CPC DSK File\r\nDisk-Info\r\n", 34);

        for (int t = 0; t < disk->track_count; t++)
        {
            for (int s = 0; s < disk->side_count; s++)
            {
                header[0x34 + t * disk->side_count + s] = (uint8_t)(track_size[t][s] / 256);
            }
        }
    }

    memcpy(header + 0x22, "BadZX         ", 14);
    header[0x30] = disk->track_count;
    header[0x31] = disk->side_count;
}

static void write_image_track(uint8_t* block, const UPD_Track* tr, int t, int s)
{
    memcpy(block, "Track-Info\r\n", 12);
    block[0x10] = (uint8_t)t;
    block[0x11] = (uint8_t)s;
    block[0x14] = tr->sector_size_n;
    block[0x15] = tr->sector_count;
    block[0x16] = tr->gap3;
    block[0x17] = tr->filler;

    uint8_t* data = block + 0x100;

    for (int i = 0; i < tr->sector_count; i++)
    {
        const UPD_Sector* sec = &tr->sectors[i];
        uint8_t* si = block + 0x18 + 8 * i;

        si[0] = sec->c;
        si[1] = sec->h;
        si[2] = sec->r;
        si[3] = sec->n;
        si[4] = sec->st1;
        si[5] = sec->st2;
        bytes_write16(si + 6, sec->data_length);
        memcpy(data, sec->data, sec->data_length);
        data += sec->data_length;
    }
}

bool UPD_insert_disk(int unit, const char* file_name)
{
    if (unit >= 4 || file_name == NULL)
    {
        return false;
    }

    UPD_eject_disk(unit);

    uint8_t* buffer;
    size_t length;
    if (File_read(file_name, UPD_MAX_FILE_SIZE, &buffer, &length) != FILE_READ_OK)
    {
        return false;
    }

    UPD_Disk* disk = (UPD_Disk*)calloc(1, sizeof(UPD_Disk));
    if (disk == NULL)
    {
        free(buffer);
        return false;
    }

    const bool ok = parse_dsk(disk, buffer, length);
    free(buffer);

    if (!ok)
    {
        free_disk(disk);
        return false;
    }

    disk->path = string_copy(file_name);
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

    UPD_Disk* disk = calloc(1, sizeof(UPD_Disk));
    if (disk == NULL)
    {
        return false;
    }

    disk->track_count = EMPTY_DISK_TRACKS;
    disk->side_count = 1;

    for (int t = 0; t < EMPTY_DISK_TRACKS; t++)
    {
        UPD_Track* track = &disk->tracks[t][0];
        track->sector_size_n = EMPTY_DISK_SIZE_N;
        track->gap3 = EMPTY_DISK_GAP3;
        track->filler = EMPTY_DISK_FILLER;

        for (int i = 0; i < EMPTY_DISK_SECTORS; i++)
        {
            UPD_Sector* sector = &track->sectors[i];
            sector->c = (uint8_t)t;
            sector->r = (uint8_t)(i + 1);
            sector->n = EMPTY_DISK_SIZE_N;
            sector->size = sector_bytes(EMPTY_DISK_SIZE_N);
            sector->data_length = sector->size;
            sector->copies = 1;
            sector->data = malloc(sector->size);
            if (sector->data == NULL)
            {
                free_disk(disk);
                return false;
            }

            memset(sector->data, EMPTY_DISK_FILLER, sector->size);
            track->sector_count++;
        }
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

    // abort a running command on this drive, as the disk is gone
    if (phase == PH_EXEC && op.unit == unit)
    {
        op.trk = NULL;
        op.sec = NULL;
        finish(ST0_IC_ABNORMAL | ST0_NR, 0, 0);
    }

    free_disk(UPD_disks[unit]);
    UPD_disks[unit] = NULL;
    Rewind_clear();
    drives[unit].ready = drives[unit].ready_target = false;
    drives[unit].flipped = false;
}

bool UPD_save_disk(int unit, const char* file_name)
{
    if (unit >= 4 || UPD_disks[unit] == NULL || file_name == NULL)
    {
        return false;
    }

    UPD_Disk* disk = UPD_disks[unit];

    uint32_t track_size[UPD_MAX_TRACKS][UPD_MAX_SIDES];
    uint32_t standard_size = 0;
    const bool standard = can_save_standard(disk, &standard_size);

    if (!get_track_sizes(disk, track_size))
    {
        return false;
    }

    size_t length = 0x100;
    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            length += track_size[t][s] == 0 ? 0 : standard ? standard_size : track_size[t][s];
        }
    }

    uint8_t* image = calloc(length, 1);
    if (image == NULL)
    {
        return false;
    }

    write_image_header(image, disk, track_size, standard, standard_size);

    uint8_t* block = image + 0x100;

    for (int t = 0; t < disk->track_count; t++)
    {
        for (int s = 0; s < disk->side_count; s++)
        {
            if (track_size[t][s] == 0)
            {
                continue;
            }

            write_image_track(block, &disk->tracks[t][s], t, s);
            block += standard ? standard_size : track_size[t][s];
        }
    }

    const bool ok = File_write(file_name, image, length) == FILE_WRITE_OK;
    free(image);

    // file_name can be the path of the disk
    char* path = ok ? string_copy(file_name) : NULL;
    if (path == NULL)
    {
        return false;
    }

    free(disk->path);
    disk->path = path;
    disk->modified = false;
    return true;
}
#pragma endregion

#pragma region Ports
uint8_t UPD_io_read(uint16_t port)
{
    sync_to_source();

    switch (port & 0xf002)
    {
        case 0x2000:
            return read_status();
        case 0x3000:
            return read_data();
    }

    return 0xff;
}

void UPD_io_write(uint16_t port, uint8_t value)
{
    sync_to_source();

    switch (port & 0xf002)
    {
        case 0x1000:
            UPD_set_motor((value & 0x08) != 0);
            break;
        case 0x3000:
            write_data(value);
            break;
    }
}
#pragma endregion
