#include "tape_pzx.h"

#include <stdlib.h>
#include <string.h>
#include "bytes.h"
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TACTS_PER_MS            3500

#define TAG_SIZE                4
#define BLOCK_HEADER_SIZE       8
#define MAJOR_VERSION           1
#define VERSION_SIZE            2
#define DATA_HEADER_SIZE        8
#define LEVEL_BIT               0x80000000u
#define STOP_48K                1

#define TZX_ID_STANDARD         0x10
#define TZX_ID_TURBO            0x11
#define TZX_ID_PURE_TONE        0x12
#define TZX_ID_PULSE_SEQUENCE   0x13
#define TZX_ID_PURE_DATA        0x14
#define TZX_ID_PAUSE            0x20
#define TZX_ID_GROUP_START      0x21
#define TZX_ID_GROUP_END        0x22
#define TZX_ID_STOP_48K         0x2a
#define TZX_ID_TEXT             0x30
#define TZX_ID_ARCHIVE_INFO     0x32
#define TZX_COMMENT             0xff
#define TZX_MAX_PULSE           0xffff
#define TZX_MAX_SEQUENCE        255
#define TZX_MAX_TEXT            255
#define TZX_MAX_DATA            0xffffffu
#define NO_BLOCK                ((size_t)-1)

#define ROM_PILOT_PULSE         2168
#define ROM_PILOT_COUNT_HEADER  8063
#define ROM_PILOT_COUNT_DATA    3223
#define ROM_SYNC1_PULSE         667
#define ROM_SYNC2_PULSE         735
#define ROM_ZERO_PULSE          855
#define ROM_ONE_PULSE           1710
#define FLAG_DATA               0x80

#define PILOT_MIN_PULSES        256
#define TONE_MIN_PULSES         128
#define GROUP_MIN_BLOCKS        3
#define GAP_MAX_PULSES          3                       // Between the last bit of a block and the pilot tone of the next one
#define PAUSE_MIN_TACTS         (10 * TACTS_PER_MS)     // A shorter one is part of the signal
#define HIGH_PAUSE_MAX_TACTS    (100 * TACTS_PER_MS)    // A longer one has its first millisecond high, as the pauses of the .tzx

// A small file could ask for hours of signal
#define MAX_OUTPUT_SIZE         (32 * 1024 * 1024)
#define MAX_RUNS                (8 * 1024 * 1024)
#define MAX_PULSES              (1u << 28)

// Equal pulses, one after the other
typedef struct
{
    uint32_t duration;
    uint32_t count;
} Run;

typedef struct
{
    uint32_t pilot_pulse;
    uint32_t pilot_count;
    uint32_t sync1_pulse;
    uint32_t sync2_pulse;
    uint32_t zero_pulse;
    uint32_t one_pulse;
} Timings;

// A place in the runs
typedef struct
{
    uint32_t run;
    uint32_t pulse;
} Cursor;

typedef struct
{
    Tape_PzxResult result;  // The first error. Nothing else is written after it

    uint8_t* data;
    size_t length;
    size_t capacity;

    // The signal still not written. Its pulses are never empty: the ones of the same level are joined
    Run* runs;
    uint32_t run_count;
    uint32_t run_capacity;
    bool first_level;
    bool last_level;
    uint32_t pulse_count;   // The ones read from the file

    // The level that the player has after what is written, as each of its pulses starts with an edge
    bool level;
    bool level_known;       // Not at the start, after a stop, or after a block that can be loaded at once
    size_t pause_offset;    // The pause of the last block, if it has data and nothing follows it, or NO_BLOCK
    bool pause_forgets_level; // The last block can be loaded at once
} Converter;

static const char* const INFO_KEYS[] = { "Title", "Publisher", "Author", "Year", "Language", "Type", "Price", "Protection", "Origin" };

static void set_error(Converter* converter, Tape_PzxResult result)
{
    if (converter->result == TAPE_PZX_OK)
    {
        converter->result = result;
    }
}

// Adds bytes to the .tzx. Returns NULL after an error
static uint8_t* add_bytes(Converter* converter, size_t length)
{
    if (converter->result != TAPE_PZX_OK)
    {
        return NULL;
    }
    if (length > MAX_OUTPUT_SIZE - converter->length)
    {
        set_error(converter, TAPE_PZX_ERR_TOO_BIG);
        return NULL;
    }

    if (converter->capacity - converter->length < length)
    {
        const size_t capacity = max(converter->capacity * 2, converter->length + length);
        uint8_t* data = realloc(converter->data, capacity);
        if (data == NULL)
        {
            set_error(converter, TAPE_PZX_ERR_NO_MEMORY);
            return NULL;
        }
        converter->data = data;
        converter->capacity = capacity;
    }

    uint8_t* p = converter->data + converter->length;
    converter->length += length;
    return p;
}

#pragma region Signal
static void add_run(Converter* converter, uint32_t duration, uint32_t count)
{
    if (converter->run_count == converter->run_capacity)
    {
        const uint32_t capacity = converter->run_capacity ? converter->run_capacity * 2 : 1024;
        Run* runs = capacity <= MAX_RUNS ? realloc(converter->runs, capacity * sizeof(Run)) : NULL;
        if (runs == NULL)
        {
            set_error(converter, capacity <= MAX_RUNS ? TAPE_PZX_ERR_NO_MEMORY : TAPE_PZX_ERR_TOO_BIG);
            return;
        }
        converter->runs = runs;
        converter->run_capacity = capacity;
    }

    converter->runs[converter->run_count++] = (Run){ duration, count };
}

// Adds pulses to the signal, the first one with this level, which changes after each one
static void add_pulses(Converter* converter, bool level, uint32_t duration, uint32_t count)
{
    if (count > MAX_PULSES - converter->pulse_count)
    {
        set_error(converter, TAPE_PZX_ERR_TOO_BIG);
    }
    if (converter->result != TAPE_PZX_OK || duration == 0 || count == 0)
    {
        return;
    }
    converter->pulse_count += count;

    const bool last_level = level ^ !(count & 1);

    if (converter->run_count == 0)
    {
        converter->first_level = level;
    }
    else if (level == converter->last_level)
    {
        // The first one makes the last one longer
        Run* last = &converter->runs[converter->run_count - 1];
        const uint32_t longer = min(last->duration + duration, LEVEL_BIT - 1);
        if (last->count == 1)
        {
            last->duration = longer;
        }
        else
        {
            last->count--;
            add_run(converter, longer, 1);
        }
        count--;
    }

    if (count > 0 && converter->result == TAPE_PZX_OK)
    {
        Run* last = converter->run_count ? &converter->runs[converter->run_count - 1] : NULL;
        if (last != NULL && last->duration == duration)
        {
            last->count += count;
        }
        else
        {
            add_run(converter, duration, count);
        }
    }

    converter->last_level = last_level;
}

// Returns the duration of the next pulse, or 0 at the end
static inline uint32_t take_pulse(const Converter* converter, Cursor* cursor)
{
    if (cursor->run >= converter->run_count)
    {
        return 0;
    }

    const Run* run = &converter->runs[cursor->run];
    if (++cursor->pulse >= run->count)
    {
        cursor->run++;
        cursor->pulse = 0;
    }
    return run->duration;
}

static bool is_pilot(const Converter* converter, uint32_t run)
{
    return converter->runs[run].count >= PILOT_MIN_PULSES;
}

// Finds a pilot tone that starts after a few pulses, or none at the end of the signal. Returns the run where it starts, or -1
static int64_t find_next_block(const Converter* converter, Cursor cursor, uint32_t* gap)
{
    *gap = 0;
    for (int pulses = 0; pulses <= GAP_MAX_PULSES; pulses++)
    {
        if (cursor.run >= converter->run_count)
        {
            return pulses <= 1 ? (int64_t)converter->run_count : -1;
        }
        if (cursor.pulse == 0 && is_pilot(converter, cursor.run))
        {
            return cursor.run;
        }
        const uint32_t pulse = take_pulse(converter, &cursor);
        *gap = min(*gap + pulse, LEVEL_BIT - 1);
    }
    return -1;
}
#pragma endregion

#pragma region Blocks of the tzx
static void write_header(Converter* converter)
{
    static const uint8_t HEADER[10] = { 'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1a, 1, 20 };
    uint8_t* p = add_bytes(converter, sizeof(HEADER));
    if (p != NULL)
    {
        memcpy(p, HEADER, sizeof(HEADER));
    }
}

static void write_id(Converter* converter, uint8_t id)
{
    uint8_t* p = add_bytes(converter, 1);
    if (p != NULL)
    {
        p[0] = id;
    }
}

static void write_text(Converter* converter, const uint8_t* text, size_t length)
{
    const size_t size = min(length, TZX_MAX_TEXT);
    uint8_t* p = add_bytes(converter, 2 + size);
    if (p != NULL)
    {
        p[0] = TZX_ID_TEXT;
        p[1] = (uint8_t)size;
        memcpy(p + 2, text, size);
    }
}

// The level is low from its start. With 0 the tape stops
static void write_pause(Converter* converter, uint32_t pause_ms)
{
    do
    {
        const uint32_t part = min(pause_ms, 0xffff);
        uint8_t* p = add_bytes(converter, 3);
        if (p == NULL)
        {
            return;
        }
        p[0] = TZX_ID_PAUSE;
        bytes_write16(p + 1, part);
        pause_ms -= part;
    }
    while (pause_ms > 0);

    converter->pause_offset = NO_BLOCK;
    converter->level = false;
    converter->level_known = true;
}

// Sets the pause of the last block, which has data: an edge and then the low level
static void set_block_pause(Converter* converter, uint32_t tacts)
{
    if (converter->result != TAPE_PZX_OK)
    {
        return;
    }

    const uint32_t pause_ms = max((tacts + TACTS_PER_MS / 2) / TACTS_PER_MS, 1);
    const uint32_t part = min(pause_ms, 0xffff);
    const bool forgets_level = converter->pause_forgets_level;
    bytes_write16(converter->data + converter->pause_offset, part);
    converter->pause_offset = NO_BLOCK;
    converter->level = false;
    if (pause_ms > part)
    {
        write_pause(converter, pause_ms - part);
    }
    converter->level_known = !forgets_level;
}

// Makes the next pulse start with this level, with an empty pulse if needed
static void prepare_level(Converter* converter, bool level)
{
    if (!converter->level_known)
    {
        write_pause(converter, 1);
    }
    if (converter->level == level)
    {
        uint8_t* p = add_bytes(converter, 4);
        if (p != NULL)
        {
            p[0] = TZX_ID_PULSE_SEQUENCE;
            p[1] = 1;
            bytes_write16(p + 2, 0);
        }
        converter->level = !level;
    }
}

static void write_tone(Converter* converter, uint32_t duration, uint32_t count)
{
    while (count > 0)
    {
        const uint32_t part = min(count, 0xffff);
        uint8_t* p = add_bytes(converter, 5);
        if (p == NULL)
        {
            return;
        }
        p[0] = TZX_ID_PURE_TONE;
        bytes_write16(p + 1, duration);
        bytes_write16(p + 3, part);
        count -= part;
    }
}

// Writes a pulse in the sequence that starts at an offset, or in a new one
static void write_pulse(Converter* converter, uint32_t duration, size_t* sequence)
{
    if (*sequence == NO_BLOCK || converter->data[*sequence + 1] == TZX_MAX_SEQUENCE)
    {
        *sequence = converter->length;
        uint8_t* p = add_bytes(converter, 2);
        if (p == NULL)
        {
            return;
        }
        p[0] = TZX_ID_PULSE_SEQUENCE;
        p[1] = 0;
    }

    uint8_t* p = add_bytes(converter, 2);
    if (p != NULL)
    {
        bytes_write16(p, duration);
        converter->data[*sequence + 1]++;
    }
}

// Puts the blocks from an offset in a group, so that they are a single row in the tape manager
static void write_group(Converter* converter, size_t start)
{
    static const uint8_t GROUP[8] = { TZX_ID_GROUP_START, 6, 'P', 'u', 'l', 's', 'e', 's' };
    if (add_bytes(converter, sizeof(GROUP)) != NULL)
    {
        memmove(converter->data + start + sizeof(GROUP), converter->data + start, converter->length - sizeof(GROUP) - start);
        memcpy(converter->data + start, GROUP, sizeof(GROUP));
        write_id(converter, TZX_ID_GROUP_END);
    }
}

// Writes some runs as they are
static void write_runs(Converter* converter, const Run* runs, uint32_t count, bool level)
{
    if (count == 0 || converter->result != TAPE_PZX_OK)
    {
        return;
    }

    prepare_level(converter, level);
    converter->pause_offset = NO_BLOCK;

    const size_t start = converter->length;
    size_t sequence = NO_BLOCK;
    int block_count = 0;

    for (uint32_t i = 0; i < count && converter->result == TAPE_PZX_OK; i++)
    {
        const Run* run = &runs[i];
        if (run->count >= TONE_MIN_PULSES && run->duration <= TZX_MAX_PULSE)
        {
            write_tone(converter, run->duration, run->count);
            sequence = NO_BLOCK;
            block_count++;
        }
        else
        {
            for (uint32_t j = 0; j < run->count && converter->result == TAPE_PZX_OK; j++)
            {
                const size_t previous = sequence;
                uint32_t duration = run->duration;
                while (duration > TZX_MAX_PULSE && converter->result == TAPE_PZX_OK)
                {
                    write_pulse(converter, TZX_MAX_PULSE, &sequence);
                    write_pulse(converter, 0, &sequence);
                    duration -= TZX_MAX_PULSE;
                }
                write_pulse(converter, duration, &sequence);
                block_count += sequence != previous;
            }
        }

        converter->level ^= run->count & 1;
    }

    if (block_count >= GROUP_MIN_BLOCKS && converter->result == TAPE_PZX_OK)
    {
        write_group(converter, start);
    }
}

// Writes a block of data after its pilot tone. Returns where its bytes go, or NULL after an error
static uint8_t* write_turbo(Converter* converter, const Timings* timings, uint8_t flag, uint32_t bit_count)
{
    const uint32_t length = (bit_count + 7) / 8;
    const uint32_t rom_count = flag < FLAG_DATA ? ROM_PILOT_COUNT_HEADER : ROM_PILOT_COUNT_DATA;
    const bool is_standard = timings->pilot_pulse == ROM_PILOT_PULSE && timings->pilot_count == rom_count && timings->sync1_pulse == ROM_SYNC1_PULSE && timings->sync2_pulse == ROM_SYNC2_PULSE &&
        timings->zero_pulse == ROM_ZERO_PULSE && timings->one_pulse == ROM_ONE_PULSE && (bit_count & 7) == 0 && length <= 0xffff;

    const size_t header_size = is_standard ? 5 : 19;
    uint8_t* p = add_bytes(converter, header_size + length);
    if (p == NULL)
    {
        return NULL;
    }

    uint8_t* pause;
    if (is_standard)
    {
        p[0] = TZX_ID_STANDARD;
        pause = p + 1;
        bytes_write16(p + 3, length);
    }
    else
    {
        p[0] = TZX_ID_TURBO;
        bytes_write16(p + 1, timings->pilot_pulse);
        bytes_write16(p + 3, timings->sync1_pulse);
        bytes_write16(p + 5, timings->sync2_pulse);
        bytes_write16(p + 7, timings->zero_pulse);
        bytes_write16(p + 9, timings->one_pulse);
        bytes_write16(p + 11, timings->pilot_count);
        p[13] = (uint8_t)((bit_count - 1) % 8 + 1);
        pause = p + 14;
        bytes_write16(p + 16, length);
        p[18] = (uint8_t)(length >> 16);
    }
    bytes_write16(pause, 0);

    // The player always starts the pilot tone with a low pulse
    converter->level = timings->pilot_count & 1 ? false : true;
    converter->level_known = true;
    converter->pause_offset = (size_t)(pause - converter->data);
    converter->pause_forgets_level = true;
    return p + header_size;
}
#pragma endregion

#pragma region Blocks of data in the signal
// Finds out if a pilot tone, two pulses of sync and pairs of equal pulses make a block with a right checksum, with nothing after it but
// the end of its last bit. Returns the number of bits, or 0, and where it looked up to
static uint32_t find_data(const Converter* converter, uint32_t run, bool level, Timings* timings, Cursor* data, Cursor* end)
{
    Cursor cursor = { run + 1, 0 };
    timings->pilot_pulse = converter->runs[run].duration;
    timings->pilot_count = converter->runs[run].count;
    timings->sync1_pulse = take_pulse(converter, &cursor);
    timings->sync2_pulse = take_pulse(converter, &cursor);
    *data = cursor;
    *end = cursor;

    // The polarity of the block is the one of the ROM, which doesn't need it
    if (timings->pilot_count > 0xffff || timings->pilot_pulse > TZX_MAX_PULSE || timings->sync1_pulse > TZX_MAX_PULSE || timings->sync2_pulse > TZX_MAX_PULSE ||
        (level && timings->pilot_pulse != ROM_PILOT_PULSE))
    {
        return 0;
    }

    uint32_t values[2] = { 0, 0 };
    uint32_t bit_count = 0;
    while (true)
    {
        const uint32_t pulse = take_pulse(converter, &cursor);
        if (pulse == 0 || pulse > TZX_MAX_PULSE || take_pulse(converter, &cursor) != pulse)
        {
            break;
        }
        if (values[0] == 0)
        {
            values[0] = pulse;
        }
        else if (pulse != values[0] && values[1] == 0)
        {
            values[1] = pulse;
        }
        else if (pulse != values[0] && pulse != values[1])
        {
            break;
        }
        bit_count++;
        *end = cursor;
    }

    uint32_t gap;
    if (bit_count < 16 || (bit_count & 7) != 0 || bit_count / 8 > TZX_MAX_DATA || values[1] == 0 || find_next_block(converter, *end, &gap) < 0)
    {
        return 0;
    }
    timings->zero_pulse = min(values[0], values[1]);
    timings->one_pulse = max(values[0], values[1]);

    uint8_t checksum = 0;
    cursor = *data;
    for (uint32_t i = 0; i < bit_count; i++)
    {
        checksum ^= (uint8_t)((take_pulse(converter, &cursor) == timings->one_pulse) << (7 - (i & 7)));
        take_pulse(converter, &cursor);
    }
    return checksum == 0 ? bit_count : 0;
}

static void write_found_data(Converter* converter, const Timings* timings, Cursor cursor, uint32_t bit_count)
{
    uint8_t flag = 0;
    Cursor first = cursor;
    for (int i = 0; i < 8; i++)
    {
        flag = (uint8_t)((flag << 1) | (take_pulse(converter, &first) == timings->one_pulse));
        take_pulse(converter, &first);
    }

    uint8_t* p = write_turbo(converter, timings, flag, bit_count);
    if (p == NULL)
    {
        return;
    }

    memset(p, 0, bit_count / 8);
    for (uint32_t i = 0; i < bit_count; i++)
    {
        p[i >> 3] |= (uint8_t)((take_pulse(converter, &cursor) == timings->one_pulse) << (7 - (i & 7)));
        take_pulse(converter, &cursor);
    }
}

// Writes the signal, but for the pulse that ends the last bit of a block, if nothing follows it
static void write_signal(Converter* converter)
{
    uint32_t start = 0;                         // The first run not written
    bool start_level = converter->first_level;
    uint32_t searched = 0;                      // There is no block that starts before this run
    bool level = start_level;                   // The one of the current run
    uint32_t gap;

    for (uint32_t i = 0; i < converter->run_count && converter->result == TAPE_PZX_OK;)
    {
        Timings timings;
        Cursor data = { 0, 0 };
        Cursor end = { 0, 0 };
        const uint32_t bit_count = i >= searched && is_pilot(converter, i) ? find_data(converter, i, level, &timings, &data, &end) : 0;
        if (bit_count == 0)
        {
            if (i >= searched && is_pilot(converter, i))
            {
                searched = end.run;
            }
            level ^= converter->runs[i].count & 1;
            i++;
            continue;
        }

        // A short gap between two of these blocks is the pause of the first one
        if (converter->pause_offset != NO_BLOCK && converter->pause_forgets_level && i > start && find_next_block(converter, (Cursor){ start, 0 }, &gap) == i)
        {
            set_block_pause(converter, gap);
        }
        else
        {
            write_runs(converter, converter->runs + start, i - start, start_level);
        }
        write_found_data(converter, &timings, data, bit_count);

        // The pulses of the bits are pairs, and what is left of the last run is another one
        level ^= timings.pilot_count & 1;
        i = end.run;
        if (end.pulse > 0)
        {
            converter->runs[i].count -= end.pulse;
        }
        start = i;
        start_level = level;
    }

    // Only the end of the last bit is left
    if (converter->pause_offset == NO_BLOCK || find_next_block(converter, (Cursor){ start, 0 }, &gap) != converter->run_count)
    {
        write_runs(converter, converter->runs + start, converter->run_count - start, start_level);
        start = converter->run_count;
    }

    converter->run_count -= start;
    converter->first_level = start_level;
    if (converter->run_count > 0)
    {
        memmove(converter->runs, converter->runs + start, converter->run_count * sizeof(Run));
    }
}

// The same, without leaving anything
static void write_whole_signal(Converter* converter)
{
    write_signal(converter);
    write_runs(converter, converter->runs, converter->run_count, converter->first_level);
    converter->run_count = 0;
}

// The signal ends with silence, so the end of the last bit isn't needed. Returns true if the last block has data and can have the pause
static bool end_signal(Converter* converter)
{
    write_signal(converter);
    converter->run_count = 0;
    return converter->pause_offset != NO_BLOCK && converter->result == TAPE_PZX_OK;
}

// Takes from the end of the signal the pilot tone and the sync of the data that follows, if it can be a single block
static bool take_pilot(Converter* converter, bool data_level, Timings* timings)
{
    const Run* runs = converter->runs;
    uint32_t count = converter->run_count;
    if (count >= 2 && runs[count - 1].count == 2)
    {
        timings->sync1_pulse = timings->sync2_pulse = runs[count - 1].duration;
        count -= 2;
    }
    else if (count >= 3 && runs[count - 1].count == 1 && runs[count - 2].count == 1)
    {
        timings->sync1_pulse = runs[count - 2].duration;
        timings->sync2_pulse = runs[count - 1].duration;
        count -= 3;
    }
    else
    {
        return false;
    }

    timings->pilot_pulse = runs[count].duration;
    timings->pilot_count = runs[count].count;

    // The level of the first pulse of the pilot tone, which the player always starts low
    const bool level = converter->last_level ^ !(timings->pilot_count & 1);
    if (converter->last_level == data_level || timings->pilot_count < PILOT_MIN_PULSES || timings->pilot_count > 0xffff || timings->pilot_pulse > TZX_MAX_PULSE ||
        timings->sync1_pulse > TZX_MAX_PULSE || timings->sync2_pulse > TZX_MAX_PULSE || (level && timings->pilot_pulse != ROM_PILOT_PULSE))
    {
        return false;
    }

    converter->run_count = count;
    converter->last_level = !level;
    return true;
}
#pragma endregion

#pragma region Blocks of the pzx
static void convert_info(Converter* converter, const uint8_t* p, size_t length)
{
    if (length < VERSION_SIZE)
    {
        set_error(converter, TAPE_PZX_ERR_TRUNCATED);
        return;
    }
    if (p[0] != MAJOR_VERSION)
    {
        set_error(converter, TAPE_PZX_ERR_HEADER);
        return;
    }

    const uint8_t* end = p + length;
    p += VERSION_SIZE;
    if (p == end)
    {
        return;
    }

    const size_t start = converter->length;
    if (add_bytes(converter, 4) == NULL)
    {
        return;
    }

    // The title, and then pairs of a key and its value
    int count = 0;
    const uint8_t* key = (const uint8_t*)INFO_KEYS[0];
    size_t key_length = strlen(INFO_KEYS[0]);
    while (p < end && count < 255 && converter->length - start < 0xff00)
    {
        const uint8_t* zero = memchr(p, 0, (size_t)(end - p));
        const uint8_t* text = p;
        size_t text_length = (size_t)((zero != NULL ? zero : end) - p);
        p = zero != NULL ? zero + 1 : end;

        if (key == NULL)
        {
            key = text;
            key_length = text_length;
            continue;
        }

        uint8_t id = TZX_COMMENT;
        for (uint8_t i = 0; i < sizeof(INFO_KEYS) / sizeof(INFO_KEYS[0]); i++)
        {
            if (strlen(INFO_KEYS[i]) == key_length && memcmp(INFO_KEYS[i], key, key_length) == 0)
            {
                id = i;
            }
        }

        // A key that the .tzx doesn't have is part of the comment
        const bool has_key = id == TZX_COMMENT && !(key_length == 7 && memcmp(key, "Comment", 7) == 0);
        const size_t prefix = has_key ? min(key_length, 64) + 2 : 0;
        text_length = min(text_length, TZX_MAX_TEXT - prefix);

        if (text_length > 0)
        {
            uint8_t* entry = add_bytes(converter, 2 + prefix + text_length);
            if (entry == NULL)
            {
                return;
            }
            entry[0] = id;
            entry[1] = (uint8_t)(prefix + text_length);
            entry += 2;
            if (has_key)
            {
                memcpy(entry, key, prefix - 2);
                memcpy(entry + prefix - 2, ": ", 2);
            }
            memcpy(entry + prefix, text, text_length);
            count++;
        }
        key = NULL;
    }

    if (count == 0)
    {
        converter->length = start;
        return;
    }

    uint8_t* block = converter->data + start;
    block[0] = TZX_ID_ARCHIVE_INFO;
    bytes_write16(block + 1, (uint32_t)(converter->length - start - 3));
    block[3] = (uint8_t)count;
}

// Reads one value of a block of pulses. Returns false at its end
static bool read_value(const uint8_t** p, const uint8_t* end, uint32_t* value)
{
    if (end - *p < 2)
    {
        return false;
    }
    *value = bytes_read16(*p);
    *p += 2;
    return true;
}

static void convert_pulses(Converter* converter, const uint8_t* p, size_t length)
{
    const uint8_t* end = p + length;
    bool level = false;

    while (p < end && converter->result == TAPE_PZX_OK)
    {
        uint32_t count = 1;
        uint32_t duration = 0;
        uint32_t low = 0;
        bool completed = read_value(&p, end, &duration);
        if (completed && duration > 0x8000)
        {
            count = duration & 0x7fff;
            completed = read_value(&p, end, &duration);
        }
        if (completed && duration >= 0x8000)
        {
            completed = read_value(&p, end, &low);
            duration = ((duration & 0x7fff) << 16) | low;
        }
        if (!completed)
        {
            set_error(converter, TAPE_PZX_ERR_TRUNCATED);
            return;
        }

        add_pulses(converter, level, duration, count);
        level ^= count & 1;
    }
}

static void convert_data(Converter* converter, const uint8_t* p, size_t length)
{
    if (length < DATA_HEADER_SIZE)
    {
        set_error(converter, TAPE_PZX_ERR_TRUNCATED);
        return;
    }

    const uint32_t bit_count = bytes_read32(p) & ~LEVEL_BIT;
    const uint32_t tail = bytes_read16(p + 4);
    const int counts[2] = { p[6], p[7] };
    const uint8_t* pulses[2] = { p + DATA_HEADER_SIZE, p + DATA_HEADER_SIZE + counts[0] * 2 };
    const size_t header_size = DATA_HEADER_SIZE + ((size_t)counts[0] + counts[1]) * 2;
    const uint32_t data_length = (bit_count + 7) / 8;
    bool level = (bytes_read32(p) & LEVEL_BIT) != 0;

    if (length < header_size || length - header_size < data_length)
    {
        set_error(converter, TAPE_PZX_ERR_TRUNCATED);
        return;
    }
    const uint8_t* data = p + header_size;

    Timings timings = { 0 };
    bool has_pairs = bit_count > 0 && data_length <= TZX_MAX_DATA && counts[0] == 2 && counts[1] == 2;
    if (has_pairs)
    {
        timings.zero_pulse = bytes_read16(pulses[0]);
        timings.one_pulse = bytes_read16(pulses[1]);
        has_pairs = timings.zero_pulse && timings.one_pulse && timings.zero_pulse == bytes_read16(pulses[0] + 2) && timings.one_pulse == bytes_read16(pulses[1] + 2);
    }

    if (has_pairs)
    {
        const bool has_pilot = take_pilot(converter, level, &timings);
        uint8_t* block;
        if (has_pilot)
        {
            // Its pilot tone isn't in the signal, so what is before it is only a gap
            if (converter->pause_offset != NO_BLOCK && converter->pause_forgets_level && converter->run_count > 0)
            {
                uint32_t gap;
                if (find_next_block(converter, (Cursor){ 0, 0 }, &gap) == converter->run_count)
                {
                    set_block_pause(converter, gap);
                    converter->run_count = 0;
                }
            }
            write_whole_signal(converter);
            block = write_turbo(converter, &timings, data[0], bit_count);
        }
        else
        {
            write_whole_signal(converter);
            prepare_level(converter, level);
            block = add_bytes(converter, 11 + (size_t)data_length);
            if (block != NULL)
            {
                block[0] = TZX_ID_PURE_DATA;
                bytes_write16(block + 1, timings.zero_pulse);
                bytes_write16(block + 3, timings.one_pulse);
                block[5] = (uint8_t)((bit_count - 1) % 8 + 1);
                bytes_write16(block + 6, 0);
                bytes_write16(block + 8, data_length);
                block[10] = (uint8_t)(data_length >> 16);
                converter->pause_offset = (size_t)(block + 6 - converter->data);
                converter->pause_forgets_level = false;
                block += 11;
            }
        }
        if (block != NULL)
        {
            memcpy(block, data, data_length);
        }
    }
    else
    {
        for (uint32_t i = 0; i < bit_count && converter->result == TAPE_PZX_OK; i++)
        {
            const int bit = (data[i >> 3] >> (7 - (i & 7))) & 1;
            for (int j = 0; j < counts[bit]; j++)
            {
                add_pulses(converter, level, bytes_read16(pulses[bit] + j * 2), 1);
                level = !level;
            }
        }
    }

    add_pulses(converter, level, tail, 1);
}

static void convert_pause(Converter* converter, const uint8_t* p, size_t length)
{
    if (length < 4)
    {
        set_error(converter, TAPE_PZX_ERR_TRUNCATED);
        return;
    }

    const bool level = (bytes_read32(p) & LEVEL_BIT) != 0;
    const uint32_t tacts = bytes_read32(p) & ~LEVEL_BIT;
    if (tacts < PAUSE_MIN_TACTS)
    {
        add_pulses(converter, level, tacts, 1);
        return;
    }

    if (end_signal(converter))
    {
        set_block_pause(converter, tacts);
        return;
    }

    if (level && tacts <= HIGH_PAUSE_MAX_TACTS)
    {
        add_pulses(converter, level, tacts, 1);
        return;
    }
    if (level)
    {
        write_runs(converter, &(Run){ TACTS_PER_MS, 1 }, 1, level);
    }
    write_pause(converter, (tacts + TACTS_PER_MS / 2) / TACTS_PER_MS - level);
}

static void convert_stop(Converter* converter, const uint8_t* p, size_t length)
{
    if (length < 2)
    {
        set_error(converter, TAPE_PZX_ERR_TRUNCATED);
        return;
    }

    if (end_signal(converter))
    {
        set_block_pause(converter, 0);
    }

    if (bytes_read16(p) == STOP_48K)
    {
        uint8_t* block = add_bytes(converter, 5);
        if (block != NULL)
        {
            block[0] = TZX_ID_STOP_48K;
            bytes_write32(block + 1, 0);
        }
    }
    else
    {
        write_pause(converter, 0);
    }
    converter->pause_offset = NO_BLOCK;
    converter->level_known = false;
}

static void convert_browse_point(Converter* converter, const uint8_t* p, size_t length)
{
    // Not between a block and the pulse that ends its last bit
    if (converter->run_count > 1)
    {
        write_signal(converter);
    }
    write_text(converter, p, length);
}
#pragma endregion

static bool is_tag(const uint8_t* p, const char* tag)
{
    return memcmp(p, tag, TAG_SIZE) == 0;
}

bool Tape_pzx_is_pzx(const uint8_t* file, size_t length)
{
    return length >= BLOCK_HEADER_SIZE && is_tag(file, "PZXT");
}

Tape_PzxResult Tape_pzx_to_tzx(const uint8_t* file, size_t length, uint8_t** tzx, size_t* tzx_length)
{
    Converter converter = { 0 };
    converter.pause_offset = NO_BLOCK;
    write_header(&converter);

    size_t index = 0;
    while (index < length && converter.result == TAPE_PZX_OK)
    {
        if (length - index < BLOCK_HEADER_SIZE || length - index - BLOCK_HEADER_SIZE < bytes_read32(file + index + TAG_SIZE))
        {
            set_error(&converter, TAPE_PZX_ERR_TRUNCATED);
            break;
        }

        const uint8_t* tag = file + index;
        const uint8_t* p = tag + BLOCK_HEADER_SIZE;
        const size_t size = bytes_read32(tag + TAG_SIZE);
        index += BLOCK_HEADER_SIZE + size;

        // The blocks that aren't known are skipped
        if (is_tag(tag, "PZXT"))
        {
            convert_info(&converter, p, size);
        }
        else if (is_tag(tag, "PULS"))
        {
            convert_pulses(&converter, p, size);
        }
        else if (is_tag(tag, "DATA"))
        {
            convert_data(&converter, p, size);
        }
        else if (is_tag(tag, "PAUS"))
        {
            convert_pause(&converter, p, size);
        }
        else if (is_tag(tag, "STOP"))
        {
            convert_stop(&converter, p, size);
        }
        else if (is_tag(tag, "BRWS"))
        {
            convert_browse_point(&converter, p, size);
        }
    }
    end_signal(&converter);

    free(converter.runs);
    if (converter.result != TAPE_PZX_OK)
    {
        free(converter.data);
        return converter.result;
    }

    *tzx = converter.data;
    *tzx_length = converter.length;
    return TAPE_PZX_OK;
}
