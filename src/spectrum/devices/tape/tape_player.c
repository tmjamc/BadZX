#include "tape_player.h"

#include <stdlib.h>
#include "array.h"
#include "compiler.h"
#include "ula.h"
#include "models.h"
#include "bytes.h"
#include "settings.h"
#include "tape_pulses.h"
#include "tape_ear_tracker.h"
#include "memory.h"
#include "z80.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MAX_STEPS              (256 * 1024)
#define MAX_LOOP_DEPTH         8
#define TAPE_HZ                3500000
#define TAPE_SAMPLE_LEVEL      3000
#define RECORDING_TACTS_SHIFT  14 // About the time of a byte of the ROM, for the progress
#define RECORDING_IDLE_SECONDS 3
#define RECORDING_MAX_SAMPLES  4096
#define NO_FLAG_BYTE           0x40
#define LAST_EAR_LEVEL         0x20
#define NO_EDGE_TACT           (INT64_MAX / 2)
#define LD_BYTES_RET_ADDRESS   0x05e2 // The last instruction of LD-BYTES
#define LD_BYTES_FINAL_AF_     0x0145 // What the ROM leaves in AF'

typedef struct
{
    Tape_PlayerBlock* blocks;
    int count;
    size_t capacity;
} BlockList;

typedef struct
{
    int body_index;
    int remaining;
} Loop;

typedef enum
{
    STEP_PREPARE_BLOCK,
    STEP_PULSES,
    STEP_SYNC1,
    STEP_SYNC2,
    STEP_DATA,
    STEP_PAUSE_START,
    STEP_PAUSE_END,
    STEP_PURE_TONE,
    STEP_PULSE_SEQUENCE,
    STEP_RECORDING,
    STEP_PULSE_LIST,
    STEP_STOP
} Step;

Tape_PlayerBlock* Tape_player_blocks = NULL;
int Tape_player_block_count = 0;
int Tape_player_block_index = 0;
int16_t Tape_player_sample = 0;
bool Tape_player_loader_active = false;
bool Tape_player_is_playing = false;
bool Tape_player_is_loading = false;
float* Tape_player_progress_stop_points = NULL;
int Tape_player_progress_stop_points_count = 0;

static Step current_step;
static int64_t next_edge_tact;
static bool is_held = false;
static int64_t held_edge_distance;
static bool tape_signal = false;
static uint16_t pulses[0x100];
static int pulses_count = 0;
static uint32_t data_index = 0;
static uint8_t data_bits_mask = 0;
static int port_read_count = 0;
static bool ear_bit_checked = false;
static int64_t last_ear_bit_checked_tact = 0;
static float progress_total = 0.0f;
static int auto_stop_counter = 0;
static int list_version = 0; // It changes with each tape

// The last place of a recording that a loader read, where it goes on after it stops by itself
static int recording_block_index = -1; // -1 when it isn't stopped there
static uint32_t recording_data_index;
static uint8_t recording_bits_mask;
static int64_t recording_read_tact;

#pragma region Blocks
static bool block_type_is_played(Tape_BlockType type)
{
    switch (type)
    {
        case TAPE_BLOCK_STANDARD:
        case TAPE_BLOCK_TURBO:
        case TAPE_BLOCK_PURE_TONE:
        case TAPE_BLOCK_PULSE_SEQUENCE:
        case TAPE_BLOCK_PURE_DATA:
        case TAPE_BLOCK_DIRECT_RECORDING:
        case TAPE_BLOCK_CSW_RECORDING:
        case TAPE_BLOCK_GENERALIZED_DATA:
        case TAPE_BLOCK_PAUSE:
        case TAPE_BLOCK_STOP_48K:
        case TAPE_BLOCK_SET_LEVEL:
            return true;

        default:
            return false;
    }
}

static int block_call_offset(const Tape_Block* call, int n)
{
    return (int16_t)bytes_read16(call->data + (n << 1));
}

// The time of the first bytes of a recording, in the unit of the progress of the other blocks
static inline float get_recording_progress(const Tape_Block* block, uint32_t length)
{
    return (float)(((int64_t)length * 8 * block->value) >> RECORDING_TACTS_SHIFT);
}

// The same for the first pulses of a list, whose value is its time in ms
static inline float get_pulse_list_progress(const Tape_Block* block, uint32_t count)
{
    const float total = (float)(((int64_t)block->value * (TAPE_HZ / 1000)) >> RECORDING_TACTS_SHIFT);
    return block->pulse_count > 0 ? total * (float)count / (float)block->pulse_count : 0.0f;
}

static inline float get_block_progress_value(const Tape_Block* block)
{
    switch (block->type)
    {
        case TAPE_BLOCK_STANDARD:
        case TAPE_BLOCK_TURBO:
        case TAPE_BLOCK_PURE_TONE:
        case TAPE_BLOCK_PURE_DATA:
            return (float)((block->pilot_count >> 3) + block->data_length);

        case TAPE_BLOCK_PULSE_SEQUENCE:
            return (float)(block->value >> 3);

        case TAPE_BLOCK_DIRECT_RECORDING:
            return get_recording_progress(block, block->data_length);

        case TAPE_BLOCK_CSW_RECORDING:
        case TAPE_BLOCK_GENERALIZED_DATA:
            return get_pulse_list_progress(block, block->pulse_count);
    }

    return 0.0f;
}

static bool add_block(BlockList* list, const Tape_Block* block, int block_index)
{
    Tape_PlayerBlock* blocks = array_reserve(list->blocks, &list->capacity, list->count + 1, sizeof(Tape_PlayerBlock));
    if (blocks == NULL)
    {
        return false;
    }
    list->blocks = blocks;

    Tape_PlayerBlock* entry = &list->blocks[list->count++];
    entry->block = block;
    entry->block_index = block_index;

    progress_total += get_block_progress_value(block);

    if ((block->type == TAPE_BLOCK_PAUSE && block->pause_ms == 0) || block->type == TAPE_BLOCK_STOP_48K)
    {
        Tape_player_progress_stop_points_count++;
        Tape_player_progress_stop_points = realloc(Tape_player_progress_stop_points, sizeof(float) * Tape_player_progress_stop_points_count);
        Tape_player_progress_stop_points[Tape_player_progress_stop_points_count - 1] = progress_total;
    }

    return true;
}

static inline bool block_stops_tape(const Tape_Block* block)
{
    return (block->type == TAPE_BLOCK_PAUSE && block->pause_ms == 0) ||
           (block->type == TAPE_BLOCK_STOP_48K && !Model_current->paging_enabled);
}

static inline bool next_block_is_stop_or_end(int block_index)
{
    const int next_player_block_index = block_index + 1;

    return next_player_block_index >= Tape_player_block_count || block_stops_tape(Tape_player_blocks[next_player_block_index].block);
}
#pragma endregion

#pragma region Pulses and bits
// Moves the next edge, by a time in T-states of a 3.5 MHz CPU
static inline void add_tacts(int64_t tape_tacts)
{
    const int64_t cpu_hz = Model_current->cpu_hz;
    next_edge_tact += cpu_hz == TAPE_HZ ? tape_tacts : (tape_tacts * cpu_hz) / TAPE_HZ;
}

static inline void add_edge(int64_t tape_tacts)
{
    tape_signal = !tape_signal;
    add_tacts(tape_tacts);
}

static inline void next_data_bit(void)
{
    data_bits_mask >>= 1;
    if (data_bits_mask == 0)
    {
        data_bits_mask = 0x80;
        data_index++;
    }
}

static inline bool data_ended(const Tape_Block* block)
{
    return data_index == block->data_length || (block->used_bits_mask && data_index == block->data_length - 1 && (data_bits_mask & block->used_bits_mask));
}
#pragma endregion

#pragma region Direct recordings and lists of pulses
// Sets the level of the next samples of a recording, a bit each, and returns how many have it. A long silence is taken in parts
static int take_recorded_samples(const Tape_Block* block)
{
    int count = 0;
    tape_signal = (block->data[data_index] & data_bits_mask) != 0;

    do
    {
        count++;
        next_data_bit();
    }
    while (count < RECORDING_MAX_SAMPLES && !data_ended(block) && ((block->data[data_index] & data_bits_mask) != 0) == tape_signal);

    return count;
}

// Keeps the place where a recording goes on, that Tape_player_stop forgets
static void stop_by_itself(void)
{
    const int block_index = recording_block_index;
    Tape_player_stop();
    recording_block_index = block_index;
}

// A recording has no blocks to stop at, so it stops when no loader has read it for some seconds
static bool recording_must_stop(void)
{
    if (Tape_player_loader_active && ULA_tacts - last_ear_bit_checked_tact < Model_current->tacts_per_frame)
    {
        recording_data_index = data_index;
        recording_bits_mask = data_bits_mask;
        recording_read_tact = ULA_tacts;
        return false;
    }

    return Settings_current.devices.tape_auto_start_stop && ULA_tacts - recording_read_tact > (int64_t)Model_current->cpu_hz * RECORDING_IDLE_SECONDS;
}

// Goes on from the place where the recording stopped by itself, or from its start
static void start_recording(void)
{
    if (recording_block_index != Tape_player_block_index)
    {
        recording_data_index = 0;
        recording_bits_mask = 0x80;
    }
    recording_block_index = -1;
    recording_read_tact = ULA_tacts;
    data_index = recording_data_index;
    data_bits_mask = recording_bits_mask;
}

static bool is_playing_recording(void)
{
    return current_step == STEP_RECORDING || (current_step == STEP_PULSE_LIST && Tape_player_blocks[Tape_player_block_index].block->type == TAPE_BLOCK_CSW_RECORDING);
}

static inline void add_listed_pulse(uint32_t pulse)
{
    switch (pulse >> TAPE_PULSE_LEVEL_SHIFT)
    {
        case TAPE_PULSE_EDGE: tape_signal = !tape_signal; break;
        case TAPE_PULSE_LOW:  tape_signal = false;        break;
        case TAPE_PULSE_HIGH: tape_signal = true;         break;
        default:                                          break;
    }
    add_tacts(pulse & TAPE_PULSE_TACTS_MASK);
}

static void read_pulses(const Tape_Block* block)
{
    for (int i = 0; i < block->value; i++)
    {
        pulses[i] = bytes_read16(block->data + i * 2);
    }
}
#pragma endregion

#pragma region Playing a block
// Returns the first step of the block. The blocks without edges are skipped
static Step prepare_block(const Tape_Block* block)
{
    switch (block->type)
    {
        case TAPE_BLOCK_STANDARD:
        case TAPE_BLOCK_TURBO:
            pulses_count = tape_signal ? 0 : 1;
            return STEP_PULSES;

        case TAPE_BLOCK_PURE_TONE:
            pulses_count = 0;
            return STEP_PURE_TONE;

        case TAPE_BLOCK_PULSE_SEQUENCE:
            read_pulses(block);
            pulses_count = 0;
            return STEP_PULSE_SEQUENCE;

        case TAPE_BLOCK_PURE_DATA:
            pulses_count = 0;
            data_index = 0;
            data_bits_mask = 0x80;
            return STEP_DATA;

        case TAPE_BLOCK_DIRECT_RECORDING:
            if (block->data_length > 0)
            {
                start_recording();
                return STEP_RECORDING;
            }
            break;

        case TAPE_BLOCK_CSW_RECORDING:
            start_recording();
            return STEP_PULSE_LIST;

        case TAPE_BLOCK_GENERALIZED_DATA:
            data_index = 0;
            return STEP_PULSE_LIST;

        case TAPE_BLOCK_PAUSE:
        case TAPE_BLOCK_STOP_48K:
            if (block_stops_tape(block))
            {
                return STEP_STOP;
            }
            if (block->type == TAPE_BLOCK_PAUSE)
            {
                return STEP_PAUSE_END;
            }
            break;
    }

    Tape_player_block_index++;
    return STEP_PREPARE_BLOCK;
}

// Runs the steps of the tape up to the current T-state
static NO_INLINE bool process_edges(void)
{
    const int64_t now = ULA_tacts;

    while (Tape_player_is_playing && now >= next_edge_tact)
    {
        if (Tape_player_block_index >= Tape_player_block_count)
        {
            tape_signal = !tape_signal;
            Tape_player_stop();
            break;
        }

        const Tape_Block* block = Tape_player_blocks[Tape_player_block_index].block;
        Tape_player_is_loading = current_step != STEP_PREPARE_BLOCK;

        switch (current_step)
        {
            case STEP_PREPARE_BLOCK:
                if (Settings_current.devices.tape_auto_start_stop && !Tape_player_loader_active)
                {
                    stop_by_itself();
                }
                else
                {
                    current_step = prepare_block(block);
                }
                break;

            case STEP_PULSES:
                if (pulses_count != block->pilot_count)
                {
                    add_edge(block->pilot_pulse);
                    pulses_count++;
                    break;
                }

                pulses_count = 0;
                current_step = STEP_SYNC1;
                // fall through

            case STEP_SYNC1:
                if (pulses_count != 1)
                {
                    add_edge(block->sync1_pulse);
                    pulses_count++;
                    break;
                }

                pulses_count = 0;
                current_step = STEP_SYNC2;
                // fall through

            case STEP_SYNC2:
                if (pulses_count != 1)
                {
                    add_edge(block->sync2_pulse);
                    pulses_count++;
                    break;
                }

                pulses_count = 0;
                data_index = 0;
                data_bits_mask = 0x80;
                current_step = STEP_DATA;
                // fall through

            case STEP_DATA:
                if (pulses_count == 2)
                {
                    pulses_count = 0;
                    next_data_bit();
                    if (data_ended(block))
                    {
                        current_step = STEP_PAUSE_START;
                    }
                    if (!Tape_player_loader_active)
                    {
                        current_step = STEP_STOP;
                    }
                    if (current_step != STEP_DATA)
                    {
                        break;
                    }
                }

                add_edge((block->data[data_index] & data_bits_mask) ? block->one_pulse : block->zero_pulse);
                pulses_count++;
                break;

            case STEP_PAUSE_START:
                if (block->pause_ms == 0)
                {
                    Tape_player_block_index++;
                    current_step = STEP_PREPARE_BLOCK;
                }
                else if (next_block_is_stop_or_end(Tape_player_block_index))
                {
                    Tape_player_block_index++;
                    current_step = STEP_STOP;
                }
                else
                {
                    add_edge(TAPE_HZ / 1000);
                    current_step = STEP_PAUSE_END;
                }
                break;

            case STEP_PAUSE_END:
                tape_signal = false;
                add_tacts((int64_t)block->pause_ms * TAPE_HZ / 1000);
                Tape_player_is_loading = block->pause_ms < 10;
                Tape_player_block_index++;
                current_step = STEP_PREPARE_BLOCK;
                break;

            case STEP_PURE_TONE:
                if (pulses_count == block->pilot_count)
                {
                    Tape_player_block_index++;
                    current_step = STEP_PREPARE_BLOCK;
                }
                else
                {
                    add_edge(block->pilot_pulse);
                    pulses_count++;
                }
                break;

            case STEP_PULSE_SEQUENCE:
                if (pulses_count == block->value)
                {
                    Tape_player_block_index++;
                    current_step = STEP_PREPARE_BLOCK;
                }
                else
                {
                    add_edge(pulses[pulses_count++]);
                }
                break;

            case STEP_RECORDING:
                // It can hold a whole tape, with its silences, so it only counts as loading while something reads it
                Tape_player_is_loading = false;
                if (data_ended(block))
                {
                    current_step = STEP_PAUSE_START;
                }
                else if (recording_must_stop())
                {
                    recording_block_index = Tape_player_block_index;
                    stop_by_itself();
                }
                else
                {
                    add_tacts((int64_t)take_recorded_samples(block) * block->value);
                }
                break;

            case STEP_PULSE_LIST:
            {
                const bool is_recording = block->type == TAPE_BLOCK_CSW_RECORDING;
                Tape_player_is_loading = !is_recording;
                if (data_index == block->pulse_count)
                {
                    current_step = STEP_PAUSE_START;
                }
                else if (is_recording && recording_must_stop())
                {
                    recording_block_index = Tape_player_block_index;
                    stop_by_itself();
                }
                else
                {
                    add_listed_pulse(block->pulses[data_index++]);
                }
                break;
            }

            case STEP_STOP:
                tape_signal = !tape_signal;
                Tape_player_block_index++;
                Tape_player_stop();
                break;
        }
    }

    Tape_player_sample = (int16_t)(-(int)tape_signal & TAPE_SAMPLE_LEVEL);
    return tape_signal;
}
#pragma endregion

#pragma region Instant load
// Sets the registers that LD-BYTES leaves at the end of a load: C, the parity in H, and DE and IX moved past the bytes
// processed.
static void set_load_result(uint8_t parity, int processed)
{
    Z80_registers.bc.b.l = 0x01;
    Z80_registers.hl.b.h = parity;
    Z80_registers.de.w -= (uint16_t)processed;
    Z80_registers.ix.w += (uint16_t)processed;
}

// The rest of the block keeps playing from this byte, for a loader that reads it after LD-BYTES. Its first edge comes at once, and leaves
// the level that the loader keeps in C as the last one read
static bool play_rest_of_block(int index)
{
    data_index = index;
    data_bits_mask = 0x80;
    pulses_count = 0;
    next_edge_tact = ULA_tacts;
    is_held = false;
    tape_signal = !(Z80_registers.bc.b.l & LAST_EAR_LEVEL);
    Tape_player_loader_active = true;
    Tape_player_is_playing = true;
    current_step = STEP_DATA;
    return true;
}

// The tape is being loaded with the fast speed of the tape manager, which throttles the emulation
bool Tape_player_is_fast_loading(void)
{
    return Settings_current.devices.tape_fast_loading && (Tape_player_loader_active || Tape_player_is_loading);
}

bool Tape_player_instant_load(void)
{
    // With Z set in F' (NO_FLAG_BYTE), LD-BYTES stores every byte as data, until DE runs out or the tape stops in the middle of a
    // byte. The ROM loads it at the normal speed
    if ((Z80_registers.af_.b.l & NO_FLAG_BYTE) && Z80_registers.de.w)
    {
        return false;
    }

    while (Tape_player_block_index < Tape_player_block_count && block_stops_tape(Tape_player_blocks[Tape_player_block_index].block))
    {
        Tape_player_block_index++;
    }

    if (Tape_player_block_index >= Tape_player_block_count)
    {
        return false;
    }

    const Tape_Block* block = Tape_player_blocks[Tape_player_block_index].block;
    if ((block->type != TAPE_BLOCK_STANDARD && block->type != TAPE_BLOCK_TURBO) || block->data_length < 2)
    {
        return false;
    }

    Z80_registers.pc.w = LD_BYTES_RET_ADDRESS;

    const uint8_t* data_ptr = block->data;
    int length = block->data_length;

    int read = length - 1;
    if (read > Z80_registers.de.w)
    {
        read = Z80_registers.de.w;
    }

    int processed = 0;

    bool verify = !(Z80_registers.af_.b.l & 0x01);
    uint8_t requested_flag = Z80_registers.af_.b.h;
    Z80_registers.af.b.h = 0x00;

    uint8_t parity;
    Z80_registers.hl.b.l = parity = *data_ptr++;

    // With DE = 0, LD-BYTES returns after the first byte, without comparing it with the flag in A'. The loader reads the rest itself
    if (!Z80_registers.de.w)
    {
        Z80_registers.bc.b.h = 0xb0;
        Z80_registers.af.b.h = parity;
        Z80_cp_byte(0x01);

        set_load_result(parity, processed);

        return play_rest_of_block(1);
    }

    Z80_registers.af_.w = LD_BYTES_FINAL_AF_;

    Z80_registers.af.b.h = requested_flag;
    Z80_xor_byte(parity);
    if (Z80_registers.af.b.h)
    {
        Z80_registers.af.b.l &= 0xfe;
        set_load_result(parity, processed);

        goto done;
    }

    if (read)
    {
        Z80_registers.hl.b.l = data_ptr[read - 1];
    }

    if (verify)
    {
        for (processed = 0; processed < read; processed++)
        {
            parity ^= data_ptr[processed];
            if (data_ptr[processed] != Memory_read(Z80_registers.ix.w + (uint16_t)processed))
            {
                Z80_registers.hl.b.l = data_ptr[processed];
                Z80_registers.af.b.l &= 0xfe;
                set_load_result(parity, processed);

                goto done;
            }
        }
    }
    else
    {
        for (processed = 0; processed < read; processed++)
        {
            parity ^= data_ptr[processed];
            Memory_write(Z80_registers.ix.w + (uint16_t)processed, data_ptr[processed]);
        }
    }

    if (Z80_registers.de.w == processed && read + 1 < length)
    {
        parity ^= data_ptr[read];
        Z80_registers.af.b.h = parity;
        Z80_cp_byte(0x01);
        Z80_registers.bc.b.h = 0xb0;
    }
    else
    {
        Z80_registers.bc.b.h = 0xff;
        Z80_registers.hl.b.l = 0x01;
        Z80_inc_byte_register(&Z80_registers.bc.b.h);
        Z80_registers.af.b.l &= 0xfe;
    }

    set_load_result(parity, processed);

    processed += 2;
    if (!Z80_registers.de.w && processed < length)
    {
        return play_rest_of_block(processed);
    }

done:
    Tape_player_stop();
    tape_signal = false; // As its pause would leave it. If the level of an earlier load stayed, the next block could lose its first edge
    Tape_player_block_index++;

    return true;
}
#pragma endregion

#pragma region List of blocks
Tape_PlayerListResult Tape_player_build_block_list(void)
{
    list_version++;
    progress_total = 0.0f;
    free(Tape_player_progress_stop_points);
    Tape_player_progress_stop_points = NULL;
    Tape_player_progress_stop_points_count = 0;

    Tape_player_stop();

    BlockList list = { NULL, 0, 0 };
    Tape_PlayerListResult result = TAPE_PLAYER_LIST_OK;

    Loop loops[MAX_LOOP_DEPTH];
    int loop_depth = 0;
    int ignored_loop_depth = 0;

    int call_index = -1;
    int call_entry = 0;

    int steps = 0;
    int index = 0;

    while (index >= 0 && index < Tape_block_count)
    {
        if (++steps > MAX_STEPS)
        {
            result = TAPE_PLAYER_LIST_TRUNCATED;
            break;
        }

        const Tape_Block* block = &Tape_blocks[index];
        int next = index + 1;

        switch (block->type)
        {
            case TAPE_BLOCK_JUMP:
                next = index + block->value;
                break;

            case TAPE_BLOCK_LOOP_START:
                if (loop_depth < MAX_LOOP_DEPTH)
                {
                    loops[loop_depth].body_index = next;
                    loops[loop_depth].remaining = block->value > 0 ? block->value : 1;
                    loop_depth++;
                }
                else
                {
                    ignored_loop_depth++;
                }
                break;

            case TAPE_BLOCK_LOOP_END:
                if (ignored_loop_depth > 0)
                {
                    ignored_loop_depth--;
                }
                else if (loop_depth > 0)
                {
                    Loop* loop = &loops[loop_depth - 1];
                    if (--loop->remaining > 0)
                    {
                        next = loop->body_index;
                    }
                    else
                    {
                        loop_depth--;
                    }
                }
                break;

            case TAPE_BLOCK_CALL_SEQUENCE:
                if (call_index < 0 && block->value > 0)
                {
                    call_index = index;
                    call_entry = 0;
                    next = index + block_call_offset(block, 0);
                }
                break;

            case TAPE_BLOCK_RETURN:
                if (call_index >= 0)
                {
                    const Tape_Block* call = &Tape_blocks[call_index];
                    if (++call_entry < call->value)
                    {
                        next = call_index + block_call_offset(call, call_entry);
                    }
                    else
                    {
                        next = call_index + 1;
                        call_index = -1;
                    }
                }
                break;

            default:
                if (block_type_is_played(block->type) && !add_block(&list, block, index))
                {
                    free(list.blocks);
                    return TAPE_PLAYER_LIST_ERR_NO_MEMORY;
                }
                break;
        }

        index = next;
    }

    free(Tape_player_blocks);
    Tape_player_blocks = list.blocks;
    Tape_player_block_count = list.count;
    Tape_player_block_index = 0;
    tape_signal = false;

    for (int i = 0; i < Tape_player_progress_stop_points_count; i++)
    {
        Tape_player_progress_stop_points[i] /= progress_total;
    }

    return result;
}
#pragma endregion

#pragma region Play, stop and signal
void Tape_player_set_index(int block_index)
{
    tape_signal = false;

    for (int i = 0; i < Tape_player_block_count; i++)
    {
        if (Tape_player_blocks[i].block_index < block_index)
        {
            continue;
        }

        Tape_player_block_index = i;
        break;
    }
}

void Tape_player_play(bool delayed)
{
    current_step = STEP_PREPARE_BLOCK;
    next_edge_tact = ULA_tacts + (delayed ? (Model_current->tacts_per_frame - ULA_current_tact) : 1);
    is_held = false;
    Tape_player_is_playing = true;
}

void Tape_player_stop(void)
{
    Tape_player_is_playing = false;
    Tape_player_loader_active = false;
    Tape_player_is_loading = false;
    is_held = false;

    current_step = STEP_PREPARE_BLOCK;
    data_index = 0;
    pulses_count = 0;
    recording_block_index = -1;

    Tape_ear_tracker_stop();
    port_read_count = 0;
    ear_bit_checked = false;
}

void Tape_player_hold(void)
{
    if (!Tape_player_loader_active || is_held)
    {
        return;
    }

    Tape_player_get_signal(true);
    if (Tape_player_is_playing)
    {
        is_held = true;
        held_edge_distance = next_edge_tact - ULA_tacts;
        next_edge_tact = NO_EDGE_TACT;
    }
}

void Tape_player_release(void)
{
    if (is_held)
    {
        is_held = false;
        next_edge_tact = ULA_tacts + held_edge_distance;
    }
}

bool Tape_player_get_signal(bool from_ula)
{
    if (Tape_player_loader_active && !from_ula && current_step == STEP_PREPARE_BLOCK && ++auto_stop_counter >= 100)
    {
        Tape_player_loader_active = false;
    }

    if (Tape_player_is_playing && ULA_tacts >= next_edge_tact)
    {
        return process_edges();
    }

    Tape_player_sample = (int16_t)(-(int)tape_signal & TAPE_SAMPLE_LEVEL);
    return tape_signal;
}

void Tape_player_clean_up(void)
{
    list_version++;
    free(Tape_player_progress_stop_points);
    Tape_player_progress_stop_points = NULL;
    Tape_player_progress_stop_points_count = 0;
    free(Tape_player_blocks);
    Tape_player_blocks = NULL;
    Tape_player_block_count = 0;
}
#pragma endregion

#pragma region Auto play
void Tape_player_detect_loader(void)
{
    if (Tape_player_block_count == 0 || Tape_player_block_index >= Tape_player_block_count)
    {
        return;
    }

    if (ear_bit_checked)
    {
        if (!Tape_player_loader_active && (port_read_count == 0 || (int)(ULA_tacts - last_ear_bit_checked_tact) < 100))
        {
            if (port_read_count == 10)
            {
                Tape_player_loader_active = true;
                if (Settings_current.devices.tape_auto_start_stop)
                {
                    if (!Tape_player_is_playing)
                    {
                        Tape_player_play(false);
                    }
                    else if (ULA_tacts < next_edge_tact && current_step == STEP_PREPARE_BLOCK)
                    {
                        next_edge_tact = ULA_tacts;
                    }
                }
            }
            else
            {
                port_read_count++;
            }
        }
        last_ear_bit_checked_tact = ULA_tacts;
        auto_stop_counter = 0;
    }
    else if (++auto_stop_counter >= 2 && (is_playing_recording() || next_block_is_stop_or_end(Tape_player_block_index)))
    {
        auto_stop_counter = 0;
        port_read_count = 0;
        Tape_player_loader_active = false;
    }

    ear_bit_checked = false;
    Tape_ear_tracker_start();
}

// Track if bit 6 of A register is eventually checked by an AND before the next port read
void Tape_player_track_ear_bit(void)
{
    ear_bit_checked = Tape_ear_tracker_step();
    if (ear_bit_checked)
    {
        Tape_player_release(); // In case the interrupt routine didn't get to its end
    }
}
#pragma endregion

#pragma region Progress and saved state
float Tape_player_get_progress(void)
{
    if (Tape_player_block_count == 0)
    {
        return 0.0f;
    }

    if (Tape_player_block_index >= Tape_player_block_count)
    {
        return 1.0f;
    }

    float progress = 0.0f;

    for (int i = 0; i < Tape_player_block_index; i++)
    {
        progress += get_block_progress_value(Tape_player_blocks[i].block);
    }

    const Tape_Block* block = Tape_player_blocks[Tape_player_block_index].block;

    switch (block->type)
    {
        case TAPE_BLOCK_STANDARD:
        case TAPE_BLOCK_TURBO:
        case TAPE_BLOCK_PURE_DATA:
        case TAPE_BLOCK_PURE_TONE:
        case TAPE_BLOCK_PULSE_SEQUENCE:
            if (current_step == STEP_PULSES || current_step == STEP_PURE_TONE || current_step == STEP_PULSE_SEQUENCE)
            {
                progress += (float)(pulses_count >> 3);
            }
            else if (current_step == STEP_DATA)
            {
                progress += (float)(block->pilot_count >> 3);
                progress += (float)data_index;
            }
            break;

        case TAPE_BLOCK_DIRECT_RECORDING:
            if (current_step == STEP_RECORDING)
            {
                progress += get_recording_progress(block, data_index);
            }
            else if (recording_block_index == Tape_player_block_index)
            {
                progress += get_recording_progress(block, recording_data_index);
            }
            break;

        case TAPE_BLOCK_CSW_RECORDING:
        case TAPE_BLOCK_GENERALIZED_DATA:
            if (current_step == STEP_PULSE_LIST)
            {
                progress += get_pulse_list_progress(block, data_index);
            }
            else if (recording_block_index == Tape_player_block_index)
            {
                progress += get_pulse_list_progress(block, recording_data_index);
            }
            break;
    }

    return progress / progress_total;
}

void Tape_player_get_state(Tape_PlayerState* state)
{
    *state = (Tape_PlayerState)
    {
        .list_version = list_version,
        .block_index = Tape_player_block_index,
        .sample = Tape_player_sample,
        .loader_active = Tape_player_loader_active,
        .is_playing = Tape_player_is_playing,
        .is_loading = Tape_player_is_loading,
        .step = current_step,
        .next_edge_distance = next_edge_tact - ULA_tacts,
        .is_held = is_held,
        .held_edge_distance = held_edge_distance,
        .signal = tape_signal,
        .pulses_count = pulses_count,
        .data_index = data_index,
        .data_bits_mask = data_bits_mask,
        .port_read_count = port_read_count,
        .ear_bit_checked = ear_bit_checked,
        .ear_bit_checked_distance = last_ear_bit_checked_tact - ULA_tacts,
        .auto_stop_counter = auto_stop_counter,
        .recording_block_index = recording_block_index,
        .recording_data_index = recording_data_index,
        .recording_bits_mask = recording_bits_mask,
        .recording_read_distance = recording_read_tact - ULA_tacts
    };
    Tape_ear_tracker_get_state(&state->ear_tracker);
}

void Tape_player_set_state(const Tape_PlayerState* state)
{
    if (state->list_version != list_version)
    {
        return;
    }

    Tape_player_block_index = state->block_index;
    Tape_player_sample = state->sample;
    Tape_player_loader_active = state->loader_active;
    Tape_player_is_playing = state->is_playing;
    Tape_player_is_loading = state->is_loading;
    current_step = (Step)state->step;
    next_edge_tact = ULA_tacts + state->next_edge_distance;
    is_held = state->is_held;
    held_edge_distance = state->held_edge_distance;
    tape_signal = state->signal;
    pulses_count = state->pulses_count;
    data_index = state->data_index;
    data_bits_mask = state->data_bits_mask;
    port_read_count = state->port_read_count;
    ear_bit_checked = state->ear_bit_checked;
    last_ear_bit_checked_tact = ULA_tacts + state->ear_bit_checked_distance;
    auto_stop_counter = state->auto_stop_counter;
    recording_block_index = state->recording_block_index;
    recording_data_index = state->recording_data_index;
    recording_bits_mask = state->recording_bits_mask;
    recording_read_tact = ULA_tacts + state->recording_read_distance;
    Tape_ear_tracker_set_state(&state->ear_tracker);

    if (current_step == STEP_PULSE_SEQUENCE)
    {
        read_pulses(Tape_player_blocks[Tape_player_block_index].block);
    }
}
#pragma endregion
