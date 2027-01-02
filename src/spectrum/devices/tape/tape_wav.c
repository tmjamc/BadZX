#include "tape_wav.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "array.h"
#include "bytes.h"
#include "compiler.h"
#include "platform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TAPE_HZ                 3500000
#define MIN_HZ                  8000
#define MAX_HZ                  192000

#define FORMAT_PCM              1
#define FORMAT_EXTENSIBLE       0xfffe

#define CANCEL_CHECK_SAMPLES    65536

#define PILOT_MIN_PULSES        256
#define PILOT_MIN_TACTS         500
#define PILOT_MAX_TACTS         3500
#define PILOT_LONG_TACTS        1900  // Longer than any bit, even with a slow tape
#define PILOT_GAP_TACTS         4500
#define PILOT_GAP_PULSES        8
#define PILOT_MAX_GLITCH        64    // Pulses. Two pilot tones closer than this are one, with a defect
#define PILOT_SILENCE_TACTS     350000 // With one between them, there is a very short block

// The timings of the ROM, relative to its pilot pulse, as the speed of the tapes changes
#define ROM_PILOT_TACTS         2168.0f
#define ROM_PILOT_MIN_TACTS     1800.0f
#define ROM_PILOT_MAX_TACTS     2600.0f
#define ROM_ZERO_PAIR           (2.0f * 855.0f / ROM_PILOT_TACTS)
#define ROM_ONE_PAIR            (2.0f * 1710.0f / ROM_PILOT_TACTS)
#define ROM_PAIR_THRESHOLD      ((ROM_ZERO_PAIR + ROM_ONE_PAIR) / 2.0f)
#define ROM_PAIR_MIN            0.45f
#define ROM_PAIR_MAX            1.80f // Two pilot pulses are 2
#define ROM_TOLERANCE           0.15f

// A signal without pilot tone, after a block of the ROM, is kept if it has this many pulses that a loader could read
#define SIGNAL_MIN_PULSES       400
#define SIGNAL_MIN_TACTS        150
#define SIGNAL_MAX_TACTS        4000

// A pulse is bad if it's this far from its length, relative to the threshold between zeros and ones, and it costs as many good ones
#define BAD_ERROR               0.7f
#define BAD_COST                30.0f

#define TZX_STANDARD_HEADER     5
#define TZX_RECORDING_HEADER    9
#define TZX_RECORDING_MAX       0xffffffu
#define TZX_CSW_HEADER          15
#define TZX_CSW_RLE             1
#define TZX_CSW_LONG_PULSE      5
#define TZX_CSW_BLOCK_START     5     // Type and length

#define ROM_BLOCK_MAX           0xffff

typedef struct
{
    const uint8_t* data; // NULL if only the edges are known
    uint32_t count;
    int frame_size;
    int bits;
    int hz;
    int peak;
} Samples;

// The ways of reading the level of the signal. None is the best for every recording
typedef enum
{
    READER_THRESHOLD,
    READER_ZERO,
    READER_PEAKS,
    READER_ENVELOPE,
    READER_LOCAL_PEAKS,
    READER_COUNT
} Reader;

// The samples where the level changes. The level before the first one is low
typedef struct
{
    uint32_t* edges;
    uint32_t count;
    size_t capacity;
} Signal;

typedef struct
{
    uint32_t first;  // Edge where it starts
    uint32_t last;   // Edge where it ends
    float pulse;     // Average, in samples
} Pilot;

typedef struct
{
    uint8_t* data;
    size_t length;
    size_t capacity;
} Output;

static Platform_Atomic cancelled;

static inline int get_sample(const Samples* samples, uint32_t index)
{
    const uint8_t* p = samples->data + (size_t)index * samples->frame_size;
    return samples->bits == 8 ? (p[0] - 128) * 256 : (int16_t)bytes_read16(p);
}

static Tape_WavResult read_header(const uint8_t* file, size_t length, Samples* samples)
{
    if (!Tape_wav_is_wav(file, length))
    {
        return TAPE_WAV_ERR_HEADER;
    }

    bool has_format = false;
    size_t index = 12;
    while (length - index >= 8)
    {
        const uint8_t* chunk = file + index;
        size_t size = bytes_read32(chunk + 4);
        index += 8;

        if (memcmp(chunk, "fmt ", 4) == 0)
        {
            if (size < 16 || length - index < size)
            {
                return TAPE_WAV_ERR_HEADER;
            }

            const uint8_t* p = file + index;
            const int format = bytes_read16(p) == FORMAT_EXTENSIBLE && size >= 26 ? bytes_read16(p + 24) : bytes_read16(p);
            samples->hz = (int)min(bytes_read32(p + 4), MAX_HZ + 1u);
            samples->frame_size = bytes_read16(p + 12);
            samples->bits = bytes_read16(p + 14);
            if (format != FORMAT_PCM || (samples->bits != 8 && samples->bits != 16) || samples->hz < MIN_HZ || samples->hz > MAX_HZ || samples->frame_size < samples->bits / 8)
            {
                return TAPE_WAV_ERR_FORMAT;
            }
            has_format = true;
        }
        else if (memcmp(chunk, "data", 4) == 0)
        {
            if (!has_format)
            {
                return TAPE_WAV_ERR_HEADER;
            }

            // A program that didn't finish the file leaves a wrong size
            size = min(size, length - index);
            samples->data = file + index;
            samples->count = (uint32_t)(size / samples->frame_size);
            return samples->count > 0 ? TAPE_WAV_OK : TAPE_WAV_ERR_HEADER;
        }

        // The chunks have an even size
        size += size & 1;
        if (length - index < size)
        {
            break;
        }
        index += size;
    }

    return TAPE_WAV_ERR_HEADER;
}

static bool add_edge(Signal* signal, uint32_t sample)
{
    uint32_t* edges = array_reserve(signal->edges, &signal->capacity, (size_t)signal->count + 1, sizeof(uint32_t));
    if (edges == NULL)
    {
        return false;
    }
    signal->edges = edges;

    signal->edges[signal->count++] = sample;
    return true;
}

static bool read_signal(const Samples* samples, Reader reader, Signal* signal)
{
    const float peak = (float)samples->peak;
    const float decay = 180.0f / (float)samples->hz; // Of the envelope
    float high = 0.0f;
    float low = 0.0f;
    float top = 0.0f;
    bool level = false;

    for (uint32_t i = 0; i < samples->count; i++)
    {
        if (i % CANCEL_CHECK_SAMPLES == 0 && Platform_atomic_load(&cancelled))
        {
            return false;
        }

        const float value = (float)get_sample(samples, i);
        bool next = level;

        switch (reader)
        {
            case READER_THRESHOLD:
            case READER_ZERO:
            {
                const float threshold = peak * (reader == READER_THRESHOLD ? 0.10f : 0.02f);
                next = value > threshold ? true : value < -threshold ? false : level;
                break;
            }

            case READER_ENVELOPE:
            {
                high = value > high ? value : high - high * decay;
                low = value < low ? value : low - low * decay;
                const float middle = (high + low) * 0.5f;
                const float threshold = max(peak * 0.02f, (high - low) * 0.06f);
                next = value > middle + threshold ? true : value < middle - threshold ? false : level;
                break;
            }

            // The level changes when the signal comes back from its last peak
            case READER_PEAKS:
            case READER_LOCAL_PEAKS:
            {
                const float size = value < 0.0f ? -value : value;
                top = size > top ? size : top - top * decay;
                const float back = reader == READER_PEAKS ? peak * 0.15f : max(peak * 0.04f, top * 0.3f);
                if (level)
                {
                    high = max(high, value);
                    next = value >= high - back;
                    low = value;
                }
                else
                {
                    low = min(low, value);
                    next = value > low + back;
                    high = value;
                }
                break;
            }

            default:
                break;
        }

        if (next != level)
        {
            level = next;
            if (!add_edge(signal, i))
            {
                return false;
            }
        }
    }

    return true;
}

static inline float to_tacts(const Samples* samples, float length)
{
    return length * TAPE_HZ / samples->hz;
}

static inline uint32_t find_edge(const Signal* signal, uint32_t sample)
{
    uint32_t first = 0;
    uint32_t last = signal->count;
    while (first < last)
    {
        const uint32_t middle = first + (last - first) / 2;
        if (signal->edges[middle] < sample)
        {
            first = middle + 1;
        }
        else
        {
            last = middle;
        }
    }
    return first;
}

static inline float get_pulse(const Signal* signal, uint32_t edge)
{
    return (float)(signal->edges[edge + 1] - signal->edges[edge]);
}

// A run of equal bits in the data also looks like a pilot tone, but it doesn't come after a gap
static bool follows_gap(const Samples* samples, const Signal* signal, uint32_t edge)
{
    for (uint32_t i = 0; i < PILOT_GAP_PULSES; i++)
    {
        if (i >= edge || to_tacts(samples, get_pulse(signal, edge - i - 1)) > PILOT_GAP_TACTS)
        {
            return true;
        }
    }
    return false;
}

// Finds the next pilot tone, a run of equal pulses, from an edge
static bool find_pilot(const Samples* samples, const Signal* signal, uint32_t edge, Pilot* pilot)
{
    while (edge + 1 < signal->count)
    {
        // The pairs are more regular than the pulses, as the level can be off the centre
        const uint32_t first = edge;
        float sum = 0.0f;
        while (edge + 2 < signal->count)
        {
            const float pair = get_pulse(signal, edge) + get_pulse(signal, edge + 1);
            const float average = edge == first ? pair : sum / (float)(edge - first);
            if (pair < average * 0.8f - 1.0f || pair > average * 1.2f + 1.0f)
            {
                break;
            }
            sum += pair;
            edge++;
        }

        const uint32_t count = edge - first;
        if (count >= PILOT_MIN_PULSES)
        {
            const float pulse = sum / (float)count * 0.5f;
            const float tacts = to_tacts(samples, pulse);
            if (tacts >= PILOT_MIN_TACTS && tacts <= PILOT_MAX_TACTS && (tacts >= PILOT_LONG_TACTS || follows_gap(samples, signal, first)))
            {
                pilot->first = first;
                pilot->last = edge;
                pilot->pulse = pulse;
                // The bits before the tone can be close to its first pulses
                while (pilot->first < edge && get_pulse(signal, pilot->first) + get_pulse(signal, pilot->first + 1) < pulse * 1.9f)
                {
                    pilot->first++;
                }
                // The first pair out of the tone can still start with one of its pulses
                if (edge + 1 < signal->count && get_pulse(signal, edge) > pulse * 0.7f)
                {
                    pilot->last++;
                }
                return true;
            }
        }
        edge = max(edge, first + 1);
    }

    return false;
}

// Only for the exact signals: the defect of a cassette can also be a silence
static bool has_silence(const Samples* samples, const Signal* signal, uint32_t first, uint32_t last)
{
    for (uint32_t i = first; i < last; i++)
    {
        if (to_tacts(samples, get_pulse(signal, i)) > PILOT_SILENCE_TACTS)
        {
            return true;
        }
    }
    return false;
}

// Goes on over the defects of a pilot tone
static bool find_whole_pilot(const Samples* samples, const Signal* signal, uint32_t edge, Pilot* pilot)
{
    if (!find_pilot(samples, signal, edge, pilot))
    {
        return false;
    }

    Pilot next;
    while (find_pilot(samples, signal, pilot->last, &next) && next.first - pilot->last < PILOT_MAX_GLITCH &&
           next.pulse > pilot->pulse * 0.9f && next.pulse < pilot->pulse * 1.1f &&
           (samples->data != NULL || !has_silence(samples, signal, pilot->last, next.first)))
    {
        pilot->last = next.last;
        pilot->pulse = next.pulse;
    }
    return true;
}

static bool reserve(Output* output, size_t length)
{
    uint8_t* data = array_reserve(output->data, &output->capacity, output->length + length, 1);
    if (data == NULL)
    {
        return false;
    }
    output->data = data;
    return true;
}

// Reads a block with the timings of the ROM after a pilot tone. Returns its length, 0 if it isn't one or its checksum is wrong, and the
// edge where it ends
static uint32_t read_rom_block(const Samples* samples, const Signal* signal, const Pilot* pilot, uint32_t end_sample, uint8_t* data, uint32_t* end_edge)
{
    const float pilot_tacts = to_tacts(samples, pilot->pulse);
    if (pilot_tacts < ROM_PILOT_MIN_TACTS || pilot_tacts > ROM_PILOT_MAX_TACTS)
    {
        return 0;
    }

    float zero_sum = 0.0f;
    float one_sum = 0.0f;
    uint32_t ones = 0;
    uint32_t bits = 0;
    uint8_t byte = 0;
    uint8_t parity = 0;

    // After the two pulses of the sync
    uint32_t edge = pilot->last + 2;
    for (; edge + 2 < signal->count && signal->edges[edge] < end_sample && bits / 8 <= ROM_BLOCK_MAX; edge += 2)
    {
        const float pair = (get_pulse(signal, edge) + get_pulse(signal, edge + 1)) / pilot->pulse;
        if (pair < ROM_PAIR_MIN || pair > ROM_PAIR_MAX)
        {
            break;
        }

        const bool one = pair > ROM_PAIR_THRESHOLD;
        one_sum += one ? pair : 0.0f;
        zero_sum += one ? 0.0f : pair;
        ones += one;
        byte = (uint8_t)((byte << 1) | one);
        if ((++bits & 7) == 0)
        {
            data[bits / 8 - 1] = byte;
            parity ^= byte;
        }
    }

    // The end of the signal can leave one more pair
    const uint32_t length = bits / 8;
    const uint32_t zeros = bits - ones;
    if (length < 2 || length > ROM_BLOCK_MAX || (bits & 7) > 1 || parity != 0 || ones == 0 || zeros == 0)
    {
        return 0;
    }

    const float zero = zero_sum / (float)zeros;
    const float one = one_sum / (float)ones;
    if (zero < ROM_ZERO_PAIR * (1.0f - ROM_TOLERANCE) || zero > ROM_ZERO_PAIR * (1.0f + ROM_TOLERANCE) ||
        one < ROM_ONE_PAIR * (1.0f - ROM_TOLERANCE) || one > ROM_ONE_PAIR * (1.0f + ROM_TOLERANCE))
    {
        return 0;
    }

    *end_edge = edge - (bits & 7) * 2;
    return length;
}

// How well the bits of an unknown loader can be told apart: its pulses, or its pairs of them, must have two lengths. The best run of them
// counts, so the noise around the data doesn't
static float rate_signal(const Samples* samples, const Signal* signal, uint32_t edge, uint32_t end_edge, uint32_t pulses)
{
    const float min_length = 250.0f * (float)pulses * samples->hz / TAPE_HZ;
    const float max_length = 2200.0f * (float)pulses * samples->hz / TAPE_HZ;

    float zero = max_length;
    float one = max_length;
    for (int pass = 0; pass < 12; pass++)
    {
        // The first pass has them all as zeros, for the average
        const float threshold = pass == 1 ? zero : (zero + one) * 0.5f;
        float sums[2] = { 0.0f, 0.0f };
        uint32_t counts[2] = { 0, 0 };
        for (uint32_t i = edge; i + pulses < end_edge; i += pulses)
        {
            const float length = (float)(signal->edges[i + pulses] - signal->edges[i]);
            if (length >= min_length && length <= max_length)
            {
                sums[length > threshold] += length;
                counts[length > threshold]++;
            }
        }
        if (counts[0] == 0 || (counts[1] == 0 && pass > 0))
        {
            return 0.0f;
        }
        zero = sums[0] / (float)counts[0];
        one = counts[1] > 0 ? sums[1] / (float)counts[1] : zero;
    }

    const float threshold = (zero + one) * 0.5f;
    const float margin = (one - zero) * 0.5f;
    float best = 0.0f;
    float rating = 0.0f;
    for (uint32_t i = edge; i + pulses < end_edge; i += pulses)
    {
        const float length = (float)(signal->edges[i + pulses] - signal->edges[i]);
        const float middle = length > threshold ? one : zero;
        const float error = (length > middle ? length - middle : middle - length) / margin;
        rating += error < BAD_ERROR ? 1.0f : -BAD_COST;
        rating = max(rating, 0.0f);
        best = max(best, rating);
    }
    return best;
}

// The pulses from one sample to another, as they are
static bool write_csw_recording(Output* output, const Samples* samples, const Signal* signal, uint32_t start, uint32_t end)
{
    if (start == end)
    {
        return true;
    }

    uint32_t edge = find_edge(signal, start + 1);
    const uint32_t count = find_edge(signal, end) - edge + 1;
    if (!reserve(output, TZX_CSW_HEADER + (size_t)count * TZX_CSW_LONG_PULSE))
    {
        return false;
    }

    uint8_t* block = output->data + output->length;
    uint8_t* p = block + TZX_CSW_HEADER;
    for (uint32_t i = 0; i < count; i++)
    {
        const uint32_t next = i + 1 < count ? signal->edges[edge++] : end;
        const uint32_t length = next - start;
        if (length <= 0xff)
        {
            *p++ = (uint8_t)length;
        }
        else
        {
            *p++ = 0;
            bytes_write32(p, length);
            p += 4;
        }
        start = next;
    }

    block[0] = 0x18;
    bytes_write32(block + 1, (uint32_t)(p - block) - TZX_CSW_BLOCK_START);
    bytes_write16(block + 5, 0);
    bytes_write16(block + 7, samples->hz & 0xffff);
    block[9] = (uint8_t)(samples->hz >> 16);
    block[10] = TZX_CSW_RLE;
    bytes_write32(block + 11, count);
    output->length += (size_t)(p - block);
    return true;
}

static bool write_recording(Output* output, const Samples* samples, const Signal* signal, uint32_t start, uint32_t end)
{
    // A block can't hold more
    while (end - start > TZX_RECORDING_MAX * 8)
    {
        const uint32_t middle = start + TZX_RECORDING_MAX * 8;
        if (!write_recording(output, samples, signal, start, middle))
        {
            return false;
        }
        start = middle;
    }

    const uint32_t count = end - start;
    const uint32_t length = (count + 7) / 8;
    if (count == 0)
    {
        return true;
    }
    if (!reserve(output, TZX_RECORDING_HEADER + length))
    {
        return false;
    }

    uint8_t* p = output->data + output->length;
    p[0] = 0x15;
    bytes_write16(p + 1, (TAPE_HZ + samples->hz / 2) / samples->hz);
    bytes_write16(p + 3, 0);
    p[5] = (uint8_t)(count - (length - 1) * 8);
    bytes_write16(p + 6, length);
    p[8] = (uint8_t)(length >> 16);
    p += TZX_RECORDING_HEADER;
    memset(p, 0, length);

    uint32_t edge = find_edge(signal, start + 1);
    bool level = edge & 1;
    for (uint32_t i = 0; i < count; i++)
    {
        if (edge < signal->count && signal->edges[edge] == start + i)
        {
            level = !level;
            edge++;
        }
        p[i >> 3] |= (uint8_t)(level << (7 - (i & 7)));
    }

    output->length += TZX_RECORDING_HEADER + length;
    return true;
}

static uint32_t count_loader_pulses(const Samples* samples, const Signal* signal, uint32_t start, uint32_t end)
{
    uint32_t count = 0;
    for (uint32_t i = find_edge(signal, start); i + 1 < signal->count && signal->edges[i + 1] <= end; i++)
    {
        const float tacts = to_tacts(samples, get_pulse(signal, i));
        count += tacts >= SIGNAL_MIN_TACTS && tacts <= SIGNAL_MAX_TACTS;
    }
    return count;
}

// Chooses the reader that tells the bits of a part of the recording apart best
static int choose_reader(const Samples* samples, const Signal* signals, uint32_t start, uint32_t end)
{
    float pair_ratings[READER_COUNT];
    float pulse_ratings[READER_COUNT];
    bool pulse_bits = false;
    for (int i = 0; i < READER_COUNT; i++)
    {
        const Signal* signal = &signals[i];
        const uint32_t end_edge = find_edge(signal, end);
        uint32_t edge = find_edge(signal, start);
        Pilot pilot;
        if (find_whole_pilot(samples, signal, edge, &pilot) && pilot.last < end_edge)
        {
            edge = pilot.last + 2;
        }

        pair_ratings[i] = max(rate_signal(samples, signal, edge, end_edge, 2), rate_signal(samples, signal, edge + 1, end_edge, 2));
        pulse_ratings[i] = rate_signal(samples, signal, edge, end_edge, 1);

        // Some loaders have a pulse for each bit, so their pairs don't have only two lengths
        pulse_bits = pulse_bits || pulse_ratings[i] * 0.5f > pair_ratings[i] * 1.05f;
    }

    const float* ratings = pulse_bits ? pulse_ratings : pair_ratings;
    float best = 0.0f;
    for (int i = 0; i < READER_COUNT; i++)
    {
        best = max(best, ratings[i]);
    }

    // With the same bits, the peaks give the most exact pulses. This order comes from loading real tapes
    static const Reader PREFERRED[READER_COUNT] = { READER_PEAKS, READER_LOCAL_PEAKS, READER_ZERO, READER_ENVELOPE, READER_THRESHOLD };
    int choice = 0;
    while (ratings[PREFERRED[choice]] < best - (BAD_COST + 1.0f))
    {
        choice++;
    }
    return PREFERRED[choice];
}

static bool write_best_recording(Output* output, const Samples* samples, const Signal* signals, uint32_t start, uint32_t end)
{
    if (samples->data == NULL)
    {
        return write_csw_recording(output, samples, &signals[0], start, end);
    }

    int reader = choose_reader(samples, signals, start, end);
    return write_recording(output, samples, &signals[reader], start, end);
}

// Writes the part of the recording that starts with a pilot tone and ends before the next one
static bool write_part(Output* output, const Samples* samples, const Signal* signals, uint32_t start, uint32_t end)
{
    const uint32_t max_length = min((end - start) / 2 / 8, ROM_BLOCK_MAX) + 1;
    if (Platform_atomic_load(&cancelled) || !reserve(output, TZX_STANDARD_HEADER + (size_t)max_length))
    {
        return false;
    }

    uint8_t* block = output->data + output->length;
    for (int i = 0; i < READER_COUNT; i++)
    {
        Pilot pilot;
        uint32_t end_edge;
        const uint32_t margin = samples->hz / 100;
        if (!find_whole_pilot(samples, &signals[i], find_edge(&signals[i], start > margin ? start - margin : 0), &pilot) || signals[i].edges[pilot.last] >= end)
        {
            continue;
        }

        const uint32_t length = read_rom_block(samples, &signals[i], &pilot, end, block + TZX_STANDARD_HEADER, &end_edge);
        if (length == 0)
        {
            continue;
        }

        // What follows, if a loader could read it, is another block
        const uint32_t data_end = min(signals[i].edges[end_edge], end);
        const bool more = count_loader_pulses(samples, &signals[READER_THRESHOLD], data_end, end) >= SIGNAL_MIN_PULSES;
        const uint64_t pause_ms = more ? 0 : (uint64_t)(end - data_end) * 1000 / samples->hz;

        block[0] = 0x10;
        bytes_write16(block + 1, (uint32_t)min(pause_ms, 0xffff));
        bytes_write16(block + 3, length);
        output->length += TZX_STANDARD_HEADER + (size_t)length;
        return !more || write_best_recording(output, samples, signals, data_end, end);
    }

    return write_best_recording(output, samples, signals, start, end);
}

static bool write_tzx(Output* output, const Samples* samples, const Signal* signals)
{
    static const uint8_t HEADER[10] = { 'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1a, 1, 20 };
    if (!reserve(output, sizeof(HEADER)))
    {
        return false;
    }
    memcpy(output->data, HEADER, sizeof(HEADER));
    output->length = sizeof(HEADER);

    // The parts are the ones of the reader that sees more of the pilot tones
    const Signal* reference = &signals[0];
    uint32_t most_pulses = 0;
    for (int i = 0; i < READER_COUNT; i++)
    {
        Pilot pilot = { 0, 0, 0.0f };
        uint32_t pulses = 0;
        while (find_whole_pilot(samples, &signals[i], pilot.last, &pilot))
        {
            pulses += pilot.last - pilot.first;
        }
        if (pulses > most_pulses)
        {
            most_pulses = pulses;
            reference = &signals[i];
        }
    }

    Pilot pilot;
    if (!find_whole_pilot(samples, reference, 0, &pilot))
    {
        return write_best_recording(output, samples, signals, 0, samples->count);
    }

    uint32_t start = reference->edges[pilot.first];
    while (find_whole_pilot(samples, reference, pilot.last, &pilot))
    {
        const uint32_t end = reference->edges[pilot.first];
        if (!write_part(output, samples, signals, start, end))
        {
            return false;
        }
        start = end;
    }
    return write_part(output, samples, signals, start, samples->count);
}

static Tape_WavResult convert(const Samples* samples, const Signal* signals, uint8_t** tzx, size_t* tzx_length)
{
    Output output = { 0 };
    if (!write_tzx(&output, samples, signals))
    {
        free(output.data);
        return TAPE_WAV_ERR_NO_MEMORY;
    }

    *tzx = output.data;
    *tzx_length = output.length;
    return TAPE_WAV_OK;
}

bool Tape_wav_is_wav(const uint8_t* file, size_t length)
{
    return length >= 12 && memcmp(file, "RIFF", 4) == 0 && memcmp(file + 8, "WAVE", 4) == 0;
}

Tape_WavResult Tape_wav_to_tzx(const uint8_t* file, size_t length, uint8_t** tzx, size_t* tzx_length)
{
    Samples samples = { 0 };
    Tape_WavResult result = read_header(file, length, &samples);
    if (result != TAPE_WAV_OK)
    {
        return result;
    }

    for (uint32_t i = 0; i < samples.count; i++)
    {
        const int value = get_sample(&samples, i);
        samples.peak = max(samples.peak, value < 0 ? -value : value);
    }

    Signal signals[READER_COUNT] = { 0 };
    bool completed = true;
    for (int i = 0; i < READER_COUNT && completed; i++)
    {
        completed = read_signal(&samples, (Reader)i, &signals[i]);
    }
    result = completed ? convert(&samples, signals, tzx, tzx_length) : TAPE_WAV_ERR_NO_MEMORY;

    for (int i = 0; i < READER_COUNT; i++)
    {
        free(signals[i].edges);
    }
    return result;
}

Tape_WavResult Tape_wav_edges_to_tzx(uint32_t* edges, uint32_t edge_count, uint32_t sample_count, int hz, uint8_t** tzx, size_t* tzx_length)
{
    const Samples samples = { .count = sample_count, .hz = hz };

    // There is nothing to choose: every reader sees the same
    Signal signals[READER_COUNT];
    for (int i = 0; i < READER_COUNT; i++)
    {
        signals[i] = (Signal){ edges, edge_count, 0 };
    }
    return convert(&samples, signals, tzx, tzx_length);
}

void Tape_wav_cancel(void)
{
    Platform_atomic_store(&cancelled, true);
}
