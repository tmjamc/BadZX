// Headless test runner: loads each test of a list, runs it for a number of frames and saves the screen as PNG.
//
//   test_runner <list file> <tests folder> <output folder>
//
// Each line of the list is "model | frames | file | events", the file relative to the tests folder (a path
// inside a zip works too). Empty lines and lines starting with # are ignored. The list is UTF-8.
//   model:  16k, 48k, 128k, plus2, plus2a, plus3, inves or pentagon. For .z80 and .sna files the snapshot's own
//           model is used.
//   events: optional, separated by spaces. "frame:KEY" holds a key for KEY_HOLD_FRAMES frames (keys joined with +
//           are pressed together, e.g. 100:CS+SPACE), "frame:SHOT" saves an extra screenshot. A screenshot is
//           always saved after the last frame. NOSCROLL keeps SCR-CT (23692) at 255, so the ROM never stops at scroll?.
//           KEMPSTON connects a Kempston joystick (no joystick by default, its port returns the floating bus).
//           ULAPLUS enables ULAplus (without it, its ports are ordinary ones).
//           NOINSTANT turns the instant tape load off, for the tests that time the ROM loader. RESAVE saves the state as
//           .z80 right after loading the test (in the output folder) and loads it again, to test the snapshot writer;
//           RESAVESNA does the same with .sna.
//           ROM loads the file (16K, any name) as the first ROM of the model, instead of a tape or a snapshot, and the
//           machine starts from it as after a reset.
//           RECORD records the test as RZX (in the output folder) from the start, and after the last frame plays the file back
//           and compares the state it ends in with the recorded run's. "frame:RESET" resets the machine at the start of that frame.
//           "frame:BOOKMARK" inserts a bookmark in the recording. "frame:CUT500" goes back to the frame 500 of the recording and
//           records again from there, and "frame:UNDO" undoes it (or does it again) and goes on at its end. "frame:TAKEOVER", in a test that plays an .rzx, records from there as RECORD.
//           FINISH, in a test that records, also writes the small copy of the recording, plays it and compares the state it ends in.
//           REWIND goes back to states of the last minute, emulates again up to the end and compares the machine, the tape and the picture.
//           SEEK, in a test that plays or records an .rzx, goes to frames of the recording back and forward, and compares the
//           machine and the picture with the ones of a run that never goes back.
//           SAVETAPE keeps what the test saves on tape as .saved.tap (in the output folder) and lists its blocks at the end, and
//           "frame:INSERT" inserts that file, to load it again.
//           "frame:NEWDISK" inserts an empty disk in drive A, and "frame:SAVEDISK" saves the one that is there as .saved.trd or
//           .saved.dsk (in the output folder), shows its checksum and inserts that file.
//           Disks (.trd and .scl on the Pentagon, .dsk on the +3, whatever the model of the line says) start as in the
//           emulator. After the last frame a line shows how long the drive worked, the last track it reached and a checksum
//           of the state of the controller, the CPU and the RAM along the run, to compare two builds. Compare the same list:
//           the drives keep their position from one test to the next, so the checksum depends on the tests before it.
//   Keys: A-Z, 0-9, ENTER, SPACE, CS (Caps Shift) and SS (Symbol Shift).
// Each screenshot also has a .txt with the text of the screen, read with the font of the 48K ROM (? for the cells that
// don't match a character), and a .log keeps every line of text that was on the screen, in the order they appeared.
// Tapes are loaded with the LOAD "" snapshot of the model and the instant (unless NOINSTANT) and fast loading on.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"
#include "miniz.h"
#include "settings.h"
#include "game_controller.h"
#include "keyboard.h"
#include "audio.h"
#include "spectrum.h"
#include "models.h"
#include "snapshot.h"
#include "machine_state.h"
#include "rzx.h"
#include "rewind.h"
#include "ula.h"
#include "z80.h"
#include "beeper.h"
#include "tape.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "bytes.h"
#include "paths.h"
#include "platform.h"
#include "file.h"
#include "memory.h"
#include "resources.h"
#include "wd_1793.h"
#include "u_pd_765_a.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define LINE_SIZE        2048
#define PATH_SIZE        1024
#define MAX_EVENTS       128
#define KEY_HOLD_FRAMES  5
#define KEYBOARD_ROWS    8
#define SAMPLE_TACT_MASK 0x0f
#define STORED_BLOCK_MAX 65535
#define SAVED_TAPE_MAX   0x1000000
#define SAVED_DISK_MAX   (4 * 1024 * 1024)
#define ROM_FONT_ADDRESS 0x3d00
#define FONT_FIRST_CHAR  32
#define FONT_CHAR_COUNT  96
#define SCREEN_ROWS      24
#define SCREEN_COLUMNS   32
#define SCR_CT_ADDRESS   23692
#define TRANSCRIPT_FRAMES 10
#define TRANSCRIPT_LINES 8192
#define ROM_SIZE         0x4000
#define RAM_PAGE_SIZE    0x4000
#define RAM_PAGE_COUNT   8
#define DISK_CHECK_FRAMES 50
#define SEEK_COUNT       64
#define SEEK_SLICE       10
#define SEEK_ERRORS_MAX  5
#define RUN_STEP         100
#define REWIND_CHECKS         8
#define REWIND_PICTURE_FRAMES 6 // The first ones after a state use the previous ones, for GigaScreen and the flash bug
#define FNV_OFFSET       0xcbf29ce484222325ULL
#define FNV_PRIME        0x100000001b3ULL

typedef struct
{
    const char* name;
    uint8_t row;
    uint8_t bit;
} KeyName;

typedef struct
{
    int frame;
    bool shot;
    bool reset;
    bool bookmark;
    bool cut;
    uint32_t cut_frame;
    bool look;
    bool undo;
    bool take_over;
    bool insert_saved;
    bool new_disk;
    bool save_disk;
    uint8_t rows[KEYBOARD_ROWS];
} Event;

typedef enum
{
    DISK_NONE,
    DISK_BETA,
    DISK_P3DOS
} DiskType;

// What the drive did during a test
typedef struct
{
    int busy_frames;
    int max_track;
    uint64_t checksum;
} DiskActivity;

typedef struct
{
    const char* name;
    Model_Id id;
    int tape_resource_id;
} ModelName;

static const KeyName KEY_NAMES[] =
{
    { "CS", 0, 0 }, { "Z", 0, 1 }, { "X", 0, 2 }, { "C", 0, 3 }, { "V", 0, 4 },
    { "A", 1, 0 }, { "S", 1, 1 }, { "D", 1, 2 }, { "F", 1, 3 }, { "G", 1, 4 },
    { "Q", 2, 0 }, { "W", 2, 1 }, { "E", 2, 2 }, { "R", 2, 3 }, { "T", 2, 4 },
    { "1", 3, 0 }, { "2", 3, 1 }, { "3", 3, 2 }, { "4", 3, 3 }, { "5", 3, 4 },
    { "0", 4, 0 }, { "9", 4, 1 }, { "8", 4, 2 }, { "7", 4, 3 }, { "6", 4, 4 },
    { "P", 5, 0 }, { "O", 5, 1 }, { "I", 5, 2 }, { "U", 5, 3 }, { "Y", 5, 4 },
    { "ENTER", 6, 0 }, { "L", 6, 1 }, { "K", 6, 2 }, { "J", 6, 3 }, { "H", 6, 4 },
    { "SPACE", 7, 0 }, { "SS", 7, 1 }, { "M", 7, 2 }, { "N", 7, 3 }, { "B", 7, 4 },
};

static const ModelName MODEL_NAMES[] =
{
    { "16k", MODEL_ZX_SPECTRUM_16K_ID, IDR_SNAPSHOT_16K_LOAD },
    { "48k", MODEL_ZX_SPECTRUM_48K_ID, IDR_SNAPSHOT_48K_LOAD },
    { "128k", MODEL_ZX_SPECTRUM_128K_ID, IDR_SNAPSHOT_128K_LOAD },
    { "plus2", MODEL_ZX_SPECTRUM_128K_PLUS2_ID, IDR_SNAPSHOT_128K_P2_LOAD },
    { "plus2a", MODEL_ZX_SPECTRUM_128K_PLUS2A_ID, IDR_SNAPSHOT_128K_P2A_LOAD },
    { "plus3", MODEL_ZX_SPECTRUM_128K_PLUS3_ID, IDR_SNAPSHOT_128K_P3_LOAD },
    { "inves", MODEL_INVES_SPECTRUM_PLUS_ID, IDR_SNAPSHOT_INVES_LOAD },
    { "pentagon", MODEL_PENTAGON_128K_ID, IDR_SNAPSHOT_128K_PENTAGON_LOAD },
};

// The core uses these front-end symbols: the runner provides its own
Settings Settings_current;
Game_controller_JoystickData Game_controller_joystick_data[JOYSTICK_COUNT];

static uint8_t keyboard_rows[KEYBOARD_ROWS];
static char (*transcript)[SCREEN_COLUMNS + 1];
static int transcript_count;
static bool no_scroll;
static bool kempston;
static bool ulaplus;
static bool no_instant;
static bool resave;
static bool resave_sna;
static bool custom_rom;
static bool record;
static bool seek;
static bool finish;
static bool go_back;
static bool save_tape;
static DiskType disk_type;
static DiskActivity disk_activity;

void Keyboard_update(void)
{
    ULA_set_keyboard_rows(keyboard_rows);
}

void Keyboard_stop_typing(void)
{
}

void Audio_start_frame(void)
{
}

void Audio_clear_buffers(void)
{
}

void Audio_end_frame(void)
{
}

// The beeper and the tape keep state that the audio reads every 16 T-states, as in audio.c
void Audio_tact(void)
{
    if (ULA_tacts & SAMPLE_TACT_MASK)
    {
        return;
    }

    Beeper_update_sample();
    Tape_player_get_signal(false);
}

static char* trim(char* text)
{
    while (*text == ' ' || *text == '\t')
    {
        text++;
    }

    char* end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
    {
        *--end = '\0';
    }

    return text;
}

static const ModelName* find_model(const char* name)
{
    for (size_t i = 0; i < sizeof(MODEL_NAMES) / sizeof(MODEL_NAMES[0]); i++)
    {
        if (_stricmp(MODEL_NAMES[i].name, name) == 0)
        {
            return &MODEL_NAMES[i];
        }
    }

    return NULL;
}

static bool press_key(const char* name, uint8_t* rows)
{
    for (size_t i = 0; i < sizeof(KEY_NAMES) / sizeof(KEY_NAMES[0]); i++)
    {
        if (_stricmp(KEY_NAMES[i].name, name) == 0)
        {
            rows[KEY_NAMES[i].row] |= (uint8_t)(1 << KEY_NAMES[i].bit);
            return true;
        }
    }

    return false;
}

// Parses "frame:KEY+KEY" and "frame:SHOT" separated by spaces. Returns the count, or -1 if one is not valid
static int parse_events(char* text, Event* events)
{
    int count = 0;

    for (char* token = strtok(text, " \t"); token != NULL; token = strtok(NULL, " \t"))
    {
        if (_stricmp(token, "NOSCROLL") == 0)
        {
            no_scroll = true;
            continue;
        }

        if (_stricmp(token, "KEMPSTON") == 0)
        {
            kempston = true;
            continue;
        }

        if (_stricmp(token, "ULAPLUS") == 0)
        {
            ulaplus = true;
            continue;
        }

        if (_stricmp(token, "NOINSTANT") == 0)
        {
            no_instant = true;
            continue;
        }

        if (_stricmp(token, "RESAVE") == 0)
        {
            resave = true;
            continue;
        }

        if (_stricmp(token, "RESAVESNA") == 0)
        {
            resave = true;
            resave_sna = true;
            continue;
        }

        if (_stricmp(token, "ROM") == 0)
        {
            custom_rom = true;
            continue;
        }

        if (_stricmp(token, "SEEK") == 0)
        {
            seek = true;
            continue;
        }

        if (_stricmp(token, "REWIND") == 0)
        {
            go_back = true;
            continue;
        }

        if (_stricmp(token, "FINISH") == 0)
        {
            finish = true;
            continue;
        }

        if (_stricmp(token, "SAVETAPE") == 0)
        {
            save_tape = true;
            continue;
        }

        if (_stricmp(token, "RECORD") == 0)
        {
            record = true;
            continue;
        }

        char* colon = strchr(token, ':');
        if (colon == NULL || count == MAX_EVENTS)
        {
            return -1;
        }

        *colon = '\0';
        Event* event = &events[count++];
        memset(event, 0, sizeof(*event));
        event->frame = atoi(token);

        if (_stricmp(colon + 1, "SHOT") == 0)
        {
            event->shot = true;
            continue;
        }

        if (_stricmp(colon + 1, "RESET") == 0)
        {
            event->reset = true;
            continue;
        }

        if (_stricmp(colon + 1, "BOOKMARK") == 0)
        {
            event->bookmark = true;
            continue;
        }

        if (_strnicmp(colon + 1, "CUT", 3) == 0)
        {
            event->cut = true;
            event->cut_frame = (uint32_t)atoi(colon + 4);
            continue;
        }

        if (_strnicmp(colon + 1, "LOOK", 4) == 0)
        {
            event->look = true;
            event->cut_frame = (uint32_t)atoi(colon + 5);
            continue;
        }

        if (_stricmp(colon + 1, "UNDO") == 0)
        {
            event->undo = true;
            continue;
        }

        if (_stricmp(colon + 1, "INSERT") == 0)
        {
            event->insert_saved = true;
            continue;
        }

        if (_stricmp(colon + 1, "NEWDISK") == 0)
        {
            event->new_disk = true;
            continue;
        }

        if (_stricmp(colon + 1, "SAVEDISK") == 0)
        {
            event->save_disk = true;
            continue;
        }

        if (_stricmp(colon + 1, "TAKEOVER") == 0)
        {
            event->take_over = true;
            continue;
        }

        for (char* key = strtok_s(colon + 1, "+", &colon); key != NULL; key = strtok_s(NULL, "+", &colon))
        {
            if (!press_key(key, event->rows))
            {
                return -1;
            }
        }
    }

    return count;
}

static void write_big_endian32(FILE* file, uint32_t value)
{
    const uint8_t bytes[4] = { (uint8_t)(value >> 24), (uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value };
    fwrite(bytes, 1, 4, file);
}

static void write_chunk(FILE* file, const char* type, const uint8_t* data, uint32_t length)
{
    write_big_endian32(file, length);
    fwrite(type, 1, 4, file);
    fwrite(data, 1, length, file);

    mz_ulong crc = mz_crc32(MZ_CRC32_INIT, (const mz_uint8*)type, 4);
    crc = mz_crc32(crc, data, length);
    write_big_endian32(file, (uint32_t)crc);
}

// The frame as an RGB PNG, with the image data in stored (uncompressed) deflate blocks
static bool save_png(const char* file_name)
{
    const uint32_t row_size = 1 + ULA_FRAME_WIDTH * 3;
    const uint32_t raw_size = row_size * ULA_FRAME_HEIGHT;
    const uint32_t block_count = (raw_size + STORED_BLOCK_MAX - 1) / STORED_BLOCK_MAX;
    const uint32_t data_size = 2 + raw_size + block_count * 5 + 4;

    uint8_t* raw = malloc(raw_size);
    uint8_t* data = malloc(data_size);
    if (raw == NULL || data == NULL)
    {
        free(raw);
        free(data);
        return false;
    }

    for (int y = 0; y < ULA_FRAME_HEIGHT; y++)
    {
        uint8_t* row = raw + y * row_size;
        *row++ = 0;

        for (int x = 0; x < ULA_FRAME_WIDTH; x++)
        {
            const uint32_t pixel = ULA_frame[y * ULA_FRAME_WIDTH + x];
            *row++ = (uint8_t)(pixel >> 16);
            *row++ = (uint8_t)(pixel >> 8);
            *row++ = (uint8_t)pixel;
        }
    }

    uint8_t* out = data;
    *out++ = 0x78;
    *out++ = 0x01;

    for (uint32_t offset = 0; offset < raw_size; offset += STORED_BLOCK_MAX)
    {
        const uint32_t length = min(STORED_BLOCK_MAX, raw_size - offset);
        const uint32_t inverse = ~length & 0xffff;
        *out++ = (uint8_t)(offset + length == raw_size ? 1 : 0);
        *out++ = (uint8_t)length;
        *out++ = (uint8_t)(length >> 8);
        *out++ = (uint8_t)inverse;
        *out++ = (uint8_t)(inverse >> 8);
        memcpy(out, raw + offset, length);
        out += length;
    }

    const mz_ulong adler = mz_adler32(MZ_ADLER32_INIT, raw, raw_size);
    *out++ = (uint8_t)(adler >> 24);
    *out++ = (uint8_t)(adler >> 16);
    *out++ = (uint8_t)(adler >> 8);
    *out++ = (uint8_t)adler;

    FILE* file = Platform_open_file(file_name, "wb");
    if (file != NULL)
    {
        static const uint8_t signature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
        const uint8_t header[13] =
        {
            0, 0, ULA_FRAME_WIDTH >> 8, ULA_FRAME_WIDTH & 0xff,
            0, 0, ULA_FRAME_HEIGHT >> 8, ULA_FRAME_HEIGHT & 0xff,
            8, 2, 0, 0, 0
        };

        fwrite(signature, 1, sizeof(signature), file);
        write_chunk(file, "IHDR", header, sizeof(header));
        write_chunk(file, "IDAT", data, (uint32_t)(out - data));
        write_chunk(file, "IEND", NULL, 0);
        fclose(file);
    }

    free(raw);
    free(data);
    return file != NULL;
}

// The character of a screen cell, also in inverse video
static char read_cell(const uint8_t* font, int row, int column)
{
    uint8_t cell[8];
    bool empty = true;

    for (int line = 0; line < 8; line++)
    {
        const uint16_t addr = (uint16_t)(0x4000 | ((row & 0x18) << 8) | (line << 8) | ((row & 0x07) << 5) | column);
        cell[line] = Memory_read(addr);
        empty = empty && (cell[line] == 0x00 || cell[line] == 0xff);
    }

    if (empty)
    {
        return ' ';
    }

    for (int c = 0; c < FONT_CHAR_COUNT; c++)
    {
        const uint8_t* glyph = font + c * 8;
        bool normal = true;
        bool inverse = true;

        for (int line = 0; line < 8; line++)
        {
            normal = normal && cell[line] == glyph[line];
            inverse = inverse && cell[line] == (uint8_t)~glyph[line];
        }

        if (normal || inverse)
        {
            return (char)(FONT_FIRST_CHAR + c);
        }
    }

    return '?';
}

// A row of the screen as text, without the spaces at the end. False if the 48K ROM can't be read
static bool read_screen_line(int row, char* line)
{
    size_t size;
    const uint8_t* rom = File_get_resource(IDR_ROM_48K, "ROM", &size);
    if (rom == NULL || size < ROM_FONT_ADDRESS + FONT_CHAR_COUNT * 8)
    {
        return false;
    }

    for (int column = 0; column < SCREEN_COLUMNS; column++)
    {
        line[column] = read_cell(rom + ROM_FONT_ADDRESS, row, column);
    }

    int length = SCREEN_COLUMNS;
    while (length > 0 && line[length - 1] == ' ')
    {
        length--;
    }

    line[length] = '\0';
    return true;
}

static void save_text(const char* file_name)
{
    FILE* file = Platform_open_file(file_name, "w");
    if (file == NULL)
    {
        return;
    }

    for (int row = 0; row < SCREEN_ROWS; row++)
    {
        char line[SCREEN_COLUMNS + 1];
        if (read_screen_line(row, line))
        {
            fprintf(file, "%s\n", line);
        }
    }

    fclose(file);
}

// Adds the lines of the screen that weren't seen before
static void update_transcript(void)
{
    for (int row = 0; row < SCREEN_ROWS && transcript_count < TRANSCRIPT_LINES; row++)
    {
        char line[SCREEN_COLUMNS + 1];
        if (!read_screen_line(row, line) || line[0] == '\0')
        {
            continue;
        }

        bool seen = false;
        for (int i = transcript_count - 1; i >= 0 && !seen; i--)
        {
            seen = strcmp(transcript[i], line) == 0;
        }

        if (!seen)
        {
            strcpy(transcript[transcript_count++], line);
        }
    }
}

static void save_transcript(const char* output_folder, int index, const char* path)
{
    char name[PATH_SIZE];
    snprintf(name, sizeof(name), "%s" PATHS_SEPARATOR_TEXT "%02d %s.log", output_folder, index, Paths_get_file_name(path));

    FILE* file = Platform_open_file(name, "w");
    if (file == NULL)
    {
        return;
    }

    for (int i = 0; i < transcript_count; i++)
    {
        fprintf(file, "%s\n", transcript[i]);
    }

    fclose(file);
}

// After Spectrum_init the CPU is at its reset state, so the machine starts from the new ROM
static bool load_rom(const char* path)
{
    uint8_t* data = NULL;
    size_t length = 0;

    if (File_read(path, ROM_SIZE, &data, &length) != FILE_READ_OK)
    {
        return false;
    }

    const bool loaded = Memory_set_rom_page(0, data, length);
    if (loaded)
    {
        // As a custom model, so that going back keeps the ROM. The devices are the ones of the test
        const bool ay = Settings_current.devices.ay_3_8912;
        const bool beta_disk = Settings_current.devices.beta_disk;
        Model_Info model = *Model_current;
        model.rom_pages[0] = data;
        Model_set(&model);
        Settings_current.devices.ay_3_8912 = ay;
        Settings_current.devices.beta_disk = beta_disk;
    }

    free(data);
    return loaded;
}

static bool rzx_test; // The test plays an RZX recording, and stops at its end

static void print_rzx_blocks(const Rzx_Recording* recording)
{
    printf("    RZX by %s %d.%d, %d input block(s)\n", recording->creator, recording->creator_major, recording->creator_minor,
        recording->block_count);

    for (int i = 0; i < recording->block_count; i++)
    {
        const Rzx_Block* block = &recording->blocks[i];
        uint32_t fetches = 0;
        uint32_t ins = 0;
        for (uint32_t j = 0; j < block->frame_count; j++)
        {
            fetches += block->frames[j].fetch_count;
            ins += block->frames[j].in_count;
        }

        printf("    block %d: %s, T-state %u, %u frames, %u fetches, %u INs\n", i,
            block->snapshot != NULL ? block->snapshot->model->name : "no snapshot", block->tstates, block->frame_count, fetches, ins);
    }
}

// Lists the RZX blocks and starts the playback
static bool load_rzx(const char* path)
{
    Rzx_Result result;
    Rzx_Recording* recording = Rzx_read_from_file(path, &result);
    if (recording == NULL)
    {
        printf("    RZX error %d\n", (int)result);
        return false;
    }

    print_rzx_blocks(recording);
    Rzx_playback_start(recording);
    rzx_test = true;
    return true;
}

static void print_rzx_end(void)
{
    switch (Rzx_playing ? RZX_PLAYBACK_NONE : Rzx_playback_end)
    {
        case RZX_PLAYBACK_FINISHED:
            printf("    RZX finished: %u of %u frames\n", Rzx_frames_played, Rzx_frames_total);
            break;
        case RZX_PLAYBACK_DESYNC:
            printf("    RZX DESYNC at frame %u of %u: %u INs, %u recorded\n", Rzx_frames_played, Rzx_frames_total, Rzx_desync_ins_read,
                Rzx_desync_ins_recorded);
            break;
        default:
            printf("    RZX still playing: %u of %u frames\n", Rzx_frames_played, Rzx_frames_total);
            break;
    }
}

static void rzx_file_name(char* name, size_t size, const char* output_folder, int index, const char* path)
{
    snprintf(name, size, "%s" PATHS_SEPARATOR_TEXT "%02d %s.rzx", output_folder, index, Paths_get_file_name(path));
}

// Whether two states are the same: the registers that a snapshot keeps, the T-state, the paging and the RAM. Bit 7 of R is in r7; the one
// of r is only the carry of its count.
static bool same_state(const Snapshot_Z80* a, const Snapshot_Z80* b)
{
    const Z80_Registers* x = &a->registers;
    const Z80_Registers* y = &b->registers;
    return x->af.w == y->af.w && x->bc.w == y->bc.w && x->de.w == y->de.w && x->hl.w == y->hl.w &&
           x->af_.w == y->af_.w && x->bc_.w == y->bc_.w && x->de_.w == y->de_.w && x->hl_.w == y->hl_.w &&
           x->ix.w == y->ix.w && x->iy.w == y->iy.w && x->sp.w == y->sp.w && x->pc.w == y->pc.w && x->mem_ptr.w == y->mem_ptr.w &&
           x->i == y->i && ((x->r ^ y->r) & 0x7f) == 0 && ((x->r7 ^ y->r7) & 0x80) == 0 && x->q == y->q && x->iff1 == y->iff1 && x->iff2 == y->iff2 && x->im == y->im &&
           a->ula_tact == b->ula_tact && a->border == b->border && a->port_7ffd_value == b->port_7ffd_value &&
           a->port_1ffd_value == b->port_1ffd_value && a->model == b->model && memcmp(a->ram, b->ram, sizeof(a->ram)) == 0;
}

// The run stopped at the end of a frame of the ULA, inside the last frame of the recording: the playback stops there too
static void play_recording_to_end(void)
{
    while (Rzx_playing)
    {
        if (Rzx_frames_played + 1 == Rzx_frames_total && Z80_fetch_count >= Rzx_frame_fetches)
        {
            Rzx_playback_frame_end();
            break;
        }

        Spectrum_emulate_frame();
    }
}

static bool ends_in_state(const Snapshot_Z80* recorded)
{
    Snapshot_Z80* played = Snapshot_z80_capture();
    const bool same = played != NULL && Rzx_playback_end == RZX_PLAYBACK_FINISHED && same_state(recorded, played);
    Snapshot_z80_free(played);
    return same;
}

// Plays the recording from each of its bookmarks, jumping back to it from a second later
static void check_bookmarks(const char* name, const Snapshot_Z80* recorded)
{
    int count = 1;
    int same = 0;
    for (int i = 0; i < count; i++)
    {
        Rzx_Result result;
        Rzx_Recording* recording = Rzx_read_from_file(name, &result);
        if (recording == NULL)
        {
            break;
        }

        Rzx_playback_start(recording);
        count = Rzx_bookmark_count();
        Rzx_playback_jump(i);
        for (int frame = 0; frame < 50 && Rzx_frames_played + 1 < Rzx_frames_total; frame++)
        {
            Spectrum_emulate_frame();
        }
        Rzx_playback_jump(i);
        play_recording_to_end();
        same += ends_in_state(recorded);
    }

    printf("    RZX played from its bookmarks: %d of %d end in the same state\n", same, count);
}

typedef struct
{
    uint32_t frame;
    Machine_State* state;
    uint32_t picture;
} SeekPoint;

static int compare_seek_points(const void* a, const void* b)
{
    const uint32_t x = ((const SeekPoint*)a)->frame;
    const uint32_t y = ((const SeekPoint*)b)->frame;
    return x < y ? -1 : x > y;
}

static void seek_to(uint32_t frame)
{
    while (!Spectrum_seek_rzx(frame, SEEK_SLICE))
    {
    }
}

// Goes back to a frame of the recording in progress and goes on recording from there
static void cut_recording(uint32_t frame)
{
    if (!Rzx_record_review())
    {
        printf("    RZX not reviewed\n");
        return;
    }

    const uint32_t total = Rzx_frames_total;
    seek_to(frame);
    printf("    RZX recorded again from frame %u of %u\n", Rzx_frames_played, total);
    (void)Rzx_record_start(NULL);
}

// Goes back to a frame of the recording in progress, returns to the present and goes on recording, as if nothing had happened
static void look_back(uint32_t frame)
{
    if (Rzx_take_over_pending || !Rewind_save_present() || !Rzx_record_review())
    {
        printf("    RZX not looked back\n");
        return;
    }

    seek_to(frame);
    printf("    RZX looked back at frame %u of %u\n", Rzx_frames_played, Rzx_frames_total);
    if (Rzx_record_can_resume())
    {
        Spectrum_show_rewind(Rewind_count());
        Rzx_record_resume();
    }
    else
    {
        // Just after a reset
        printf("    RZX recorded again from its end\n");
        seek_to(Rzx_frames_total - min(Rzx_frames_total, RZX_END_FRAMES));
        (void)Rzx_record_start(NULL);
    }
    Rewind_forget_present();
}

// Brings back what was after the last cut and goes on recording at its end
static void undo_cut(void)
{
    if (!Rzx_undo_cut())
    {
        printf("    RZX cut not undone\n");
        return;
    }

    printf("    RZX cut undone at frame %u: %u frames\n", Rzx_frames_played, Rzx_frames_total);
    seek_to(Rzx_frames_total - min(Rzx_frames_total, RZX_END_FRAMES));
    (void)Rzx_record_start(NULL);
}

static uint32_t picture_checksum(void)
{
    return (uint32_t)mz_crc32(MZ_CRC32_INIT, (const uint8_t*)ULA_unmixed_frame, ULA_FRAME_SIZE * sizeof(uint32_t));
}

// Field by field: the structure of a chip has bytes between its fields, with anything in them
static bool same_ay(const AY_State* a, const AY_State* b)
{
    bool same = a->active_chip == b->active_chip && a->second_chip_used == b->second_chip_used;
    for (int i = 0; i < AY_CHIP_COUNT; i++)
    {
        const AY_Chip* x = &a->chips[i];
        const AY_Chip* y = &b->chips[i];
        same = same && x->selected_register == y->selected_register && memcmp(x->registers, y->registers, sizeof(x->registers)) == 0 &&
               memcmp(x->samples, y->samples, sizeof(x->samples)) == 0 && memcmp(x->tone_tick, y->tone_tick, sizeof(x->tone_tick)) == 0 &&
               memcmp(x->tone_high, y->tone_high, sizeof(x->tone_high)) == 0 && memcmp(x->tone_period, y->tone_period, sizeof(x->tone_period)) == 0 &&
               x->noise_tick == y->noise_tick && x->noise_period == y->noise_period && x->noise_value == y->noise_value && x->noise_toggle == y->noise_toggle &&
               x->env_internal_tick == y->env_internal_tick && x->env_tick == y->env_tick && x->env_period == y->env_period &&
               x->env_first == y->env_first && x->env_rev == y->env_rev && x->env_counter == y->env_counter;
    }

    return same;
}

// The first part that isn't the same in both, or NULL
static const char* different_part(const Machine_State* a, const Machine_State* b)
{
    return !same_state(a->snapshot, b->snapshot) || a->snapshot->trdos_paged != b->snapshot->trdos_paged ? "snapshot" :
           memcmp(&a->z80, &b->z80, sizeof(a->z80)) != 0 ? "Z80" :
           memcmp(&a->ula, &b->ula, sizeof(a->ula)) != 0 ? "ULA" :
           !same_ay(&a->ay, &b->ay) ? "AY" :
           a->dac_sample != b->dac_sample ? "DAC" : NULL;
}

static bool same_tape(const Tape_PlayerState* a, const Tape_PlayerState* b)
{
    // The times only matter while they are used
    return a->block_index == b->block_index && a->loader_active == b->loader_active && a->is_playing == b->is_playing && a->is_loading == b->is_loading &&
           a->step == b->step && (!a->is_playing || a->next_edge_distance == b->next_edge_distance) && a->signal == b->signal && a->pulses_count == b->pulses_count &&
           a->data_index == b->data_index && a->data_bits_mask == b->data_bits_mask && a->port_read_count == b->port_read_count &&
           a->auto_stop_counter == b->auto_stop_counter && a->recording_block_index == b->recording_block_index;
}

static bool start_playback(const char* name)
{
    Rzx_Result result;
    Rzx_Recording* recording = Rzx_read_from_file(name, &result);
    if (recording == NULL)
    {
        return false;
    }

    Rzx_playback_start(recording);
    Spectrum_set_throttle(false);
    Spectrum_update_throttling();
    return true;
}

// Without the saved states of the file: they don't have all of the machine
static void run_to(uint32_t frame)
{
    while (Rzx_playing && Rzx_frames_played < frame)
    {
        seek_to(min(frame, Rzx_frames_played + RUN_STEP));
    }
}

// Goes to frames of the recording, back and forward, and compares the machine and the picture with the ones of a run that never goes back.
// After it the recording has to end as when it's played whole
static void check_seeks(const char* name)
{
    if (!start_playback(name))
    {
        printf("    RZX not read to go to its frames\n");
        return;
    }

    // The order of the points is the one of the seeks: any frame, and the ones around the last one
    const uint32_t total = Rzx_frames_total;
    SeekPoint order[SEEK_COUNT] = { 0 };
    uint32_t random = 1;
    for (int i = 0; i < SEEK_COUNT; i++)
    {
        random = random * 1103515245 + 12345;
        const uint32_t value = random >> 8;
        const uint32_t last = i > 0 ? order[i - 1].frame : 0;
        const uint32_t frame = i % 4 == 1 ? last + 1 : i % 4 == 2 ? (last > 2 ? last - 2 : 0) : i % 8 == 3 ? last + value % 200 : value % total;
        order[i].frame = i == 0 ? total - 1 : i == 8 ? 0 : i == 16 ? 1 : i == 24 ? 2 : min(frame, total - 1);
    }

    SeekPoint sorted[SEEK_COUNT];
    memcpy(sorted, order, sizeof(sorted));
    qsort(sorted, SEEK_COUNT, sizeof(SeekPoint), compare_seek_points);
    for (int i = 0; i < SEEK_COUNT; i++)
    {
        run_to(sorted[i].frame);
        sorted[i].state = Machine_state_capture();
        sorted[i].picture = picture_checksum();
    }

    // The end of a run without seeks: from the start of the last frame it can stop in another point, if that frame has no fetches
    start_playback(name);
    play_recording_to_end();
    const Rzx_PlaybackEnd whole_end = Rzx_playback_end;
    Snapshot_Z80* whole = Snapshot_z80_capture();

    int same_machines = 0;
    int same_pictures = 0;
    int shown = 0;
    double slowest = 0;
    start_playback(name);
    run_to(order[0].frame);
    for (int i = 0; i < SEEK_COUNT && Rzx_playing; i++)
    {
        const uint64_t start = Platform_get_ticks();
        seek_to(order[i].frame);
        const double time = (double)(Platform_get_ticks() - start) * 1000 / PLATFORM_TICKS_PER_SECOND;
        slowest = i > 0 && time > slowest ? time : slowest; // The first one runs the whole recording

        const SeekPoint* expected = bsearch(&order[i], sorted, SEEK_COUNT, sizeof(SeekPoint), compare_seek_points);
        Machine_State* state = Machine_state_capture();
        const char* different = state == NULL || expected->state == NULL ? "memory" : different_part(state, expected->state);
        const bool same = different == NULL && Rzx_frames_played == expected->frame;
        // The first frames have no whole picture before them
        const bool same_picture = expected->frame <= 2 || picture_checksum() == expected->picture;
        same_machines += same;
        same_pictures += same_picture;
        if ((!same || !same_picture) && shown++ < SEEK_ERRORS_MAX)
        {
            printf("    RZX seek %d, frame %u of %u: %s DIFFERENT\n", i, Rzx_frames_played, expected->frame, different != NULL ? different : same ? "picture" : "position");
        }
        Machine_state_free(state);
    }

    play_recording_to_end();
    Snapshot_Z80* end = Snapshot_z80_capture();
    printf("    RZX seeks: %d of %d machines and %d pictures identical, the end %s\n", same_machines, SEEK_COUNT, same_pictures,
        end != NULL && whole != NULL && Rzx_playback_end == whole_end && same_state(whole, end) ? "identical" : "DIFFERENT");
    printf("    RZX slowest seek: %.0f ms\n", slowest);
    Snapshot_z80_free(end);

    // Again without running it whole before: from the states of the file, which only have what a .z80 has
    int same_snapshots = 0;
    slowest = 0;
    start_playback(name);
    uint32_t ready_seconds = 0;
    const uint32_t seconds = (total + RZX_PICTURE_FRAMES - 1) / RZX_PICTURE_FRAMES;
    for (uint32_t i = 0; i < seconds; i++)
    {
        ready_seconds += Rzx_is_second_ready(i);
    }

    for (int i = 0; i < SEEK_COUNT && Rzx_playing; i++)
    {
        const uint64_t start = Platform_get_ticks();
        seek_to(order[i].frame);
        const double time = (double)(Platform_get_ticks() - start) * 1000 / PLATFORM_TICKS_PER_SECOND;
        slowest = time > slowest ? time : slowest;

        const SeekPoint* expected = bsearch(&order[i], sorted, SEEK_COUNT, sizeof(SeekPoint), compare_seek_points);
        Snapshot_Z80* snapshot = Snapshot_z80_capture();
        same_snapshots += snapshot != NULL && expected->state != NULL && same_state(snapshot, expected->state->snapshot) && Rzx_frames_played == expected->frame;
        Snapshot_z80_free(snapshot);
    }

    play_recording_to_end();
    end = Snapshot_z80_capture();
    printf("    RZX with %u of %u seconds ready when it's opened\n", ready_seconds, seconds);
    printf("    RZX seeks as soon as it's opened: %d of %d snapshots identical, the end %s, the slowest %.0f ms\n", same_snapshots, SEEK_COUNT,
        end != NULL && whole != NULL && Rzx_playback_end == whole_end && same_state(whole, end) ? "identical" : "DIFFERENT", slowest);

    Snapshot_z80_free(end);
    Snapshot_z80_free(whole);
    for (int i = 0; i < SEEK_COUNT; i++)
    {
        Machine_state_free(sorted[i].state);
    }
}

static bool* disk_modified(void)
{
    if (disk_type == DISK_BETA)
    {
        return WD_disks[0] != NULL ? &WD_disks[0]->modified : NULL;
    }

    return disk_type == DISK_P3DOS && UPD_disks[0] != NULL ? &UPD_disks[0]->modified : NULL;
}

// Writes the small copy of a recording, plays it and compares the state it ends in
static void check_finished(const char* name, const Snapshot_Z80* recorded)
{
    char copy_name[PATH_SIZE];
    snprintf(copy_name, sizeof(copy_name), "%.*s.finished.rzx", (int)strlen(name) - 4, name);
    if (!start_playback(name))
    {
        return;
    }

    Rzx_Save* save = Rzx_finish_prepare(copy_name);
    Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
    if (save == NULL)
    {
        printf("    RZX not finished: no memory\n");
        return;
    }

    size_t length;
    Rzx_save_write(save);
    const Rzx_Result result = Rzx_save_end(save, &length);
    Rzx_Result read_result;
    Rzx_Recording* recording = result == RZX_OK ? Rzx_read_from_file(copy_name, &read_result) : NULL;
    if (recording == NULL)
    {
        printf("    RZX finished but not read: error %d\n", (int)(result != RZX_OK ? result : read_result));
        return;
    }

    printf("    RZX small copy, %u bytes:\n", (unsigned)length);
    print_rzx_blocks(recording);
    Rzx_playback_start(recording);
    Spectrum_set_throttle(false);
    play_recording_to_end();
    print_rzx_end();
    printf("    RZX small copy: state %s\n", ends_in_state(recorded) ? "identical" : "DIFFERENT");
}

// Plays the recording just made and compares the state it ends in with the one the recorded run ended in
static void check_recording(const char* name, const Snapshot_Z80* recorded)
{
    Rzx_Result result;
    Rzx_Recording* recording = Rzx_read_from_file(name, &result);
    if (recording == NULL)
    {
        printf("    RZX recorded but not read: error %d\n", (int)result);
        return;
    }

    bool* modified = disk_modified();
    const bool written = modified != NULL && *modified;
    if (modified != NULL)
    {
        *modified = false;
    }

    print_rzx_blocks(recording);
    Rzx_playback_start(recording);
    Spectrum_set_throttle(false);
    play_recording_to_end();
    print_rzx_end();
    printf("    RZX replayed state %s\n", ends_in_state(recorded) ? "identical" : "DIFFERENT");

    if (Rzx_info.block_count > 1)
    {
        check_bookmarks(name, recorded);
    }

    if (seek)
    {
        check_seeks(name);
    }

    if (finish)
    {
        check_finished(name, recorded);
    }

    if (modified != NULL)
    {
        printf("    RZX disk: %s by the recorded run, %s by the playback\n", written ? "changed" : "not changed", *modified ? "CHANGED" : "not changed");
    }
}

static bool load_disk(const char* path, DiskType type)
{
    const bool loaded = type == DISK_BETA
        ? WD_insert_disk(0, path) && Snapshot_z80_apply_beta_disk_boot(0)
        : UPD_insert_disk(0, path) && Snapshot_z80_apply_resource(IDR_SNAPSHOT_128K_P3_LOAD_DSK, NULL);
    if (loaded)
    {
        disk_type = type;
        disk_activity = (DiskActivity){ 0, 0, FNV_OFFSET };
    }

    return loaded;
}

static void add_to_checksum(const void* data, size_t length)
{
    const uint8_t* bytes = data;
    for (size_t i = 0; i < length; i++)
    {
        disk_activity.checksum = (disk_activity.checksum ^ bytes[i]) * FNV_PRIME;
    }
}

static void update_disk_activity(int frame)
{
    const bool beta = disk_type == DISK_BETA;
    const int track = beta ? WD_track : UPD_track;
    const int led = beta ? WD_led : UPD_led;
    const int state[] =
    {
        led, track, beta ? WD_drive : UPD_drive, beta ? WD_side : UPD_side, beta ? WD_sector : UPD_sector,
        beta ? WD_is_motor_on() : UPD_motor, ULA_current_tact, Z80_registers.pc.w, Z80_registers.af.w
    };
    add_to_checksum(state, sizeof(state));

    if (led != 0)
    {
        disk_activity.busy_frames++;
    }

    if (track > disk_activity.max_track)
    {
        disk_activity.max_track = track;
    }

    if (frame % DISK_CHECK_FRAMES == 0)
    {
        for (int page = 0; page < RAM_PAGE_COUNT; page++)
        {
            add_to_checksum(Memory_get_ram_page(page), RAM_PAGE_SIZE);
        }
    }
}

static bool load_test(const ModelName* model, const char* path)
{
    if (custom_rom)
    {
        return load_rom(path);
    }

    if (Paths_has_file_extension(path, "tap") || Paths_has_file_extension(path, "tzx") || Paths_has_file_extension(path, "pzx") || Paths_has_file_extension(path, "wav"))
    {
        Tape_LoadResult result;
        Tape_Image* image = Tape_read_file(path, &result);
        if (image == NULL)
        {
            return false;
        }

        Tape_insert(image);

        // The snapshots of the Inves are saved as 48K: the model is set as in the tape manager
        if (!Snapshot_z80_apply_resource(model->tape_resource_id, Model_get_info(model->id)))
        {
            return false;
        }

        Tape_player_play(true);
        return true;
    }

    if (Paths_has_file_extension(path, "trd") || Paths_has_file_extension(path, "scl"))
    {
        return load_disk(path, DISK_BETA);
    }

    if (Paths_has_file_extension(path, "dsk"))
    {
        return load_disk(path, DISK_P3DOS);
    }

    if (Paths_has_file_extension(path, "rzx"))
    {
        return load_rzx(path);
    }

    Snapshot_Z80Result result = SNAPSHOT_Z80_OK;
    Snapshot_Z80* snapshot = Snapshot_read_from_file(path, &result);

    if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
    {
        Snapshot_z80_free(snapshot);
        return false;
    }

    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
    return true;
}

// Saves the current state as .z80 (or .sna) in the output folder and loads it again
static bool resave_snapshot(const char* output_folder, int index, const char* path)
{
    char name[PATH_SIZE];
    snprintf(name, sizeof(name), "%s" PATHS_SEPARATOR_TEXT "%02d %s.resaved.%s", output_folder, index, Paths_get_file_name(path), resave_sna ? "sna" : "z80");

    Snapshot_Z80* snapshot = Snapshot_z80_capture();
    if (snapshot == NULL)
    {
        return false;
    }

    const Snapshot_Z80Result written = resave_sna ? Snapshot_sna_write(snapshot, name) : Snapshot_z80_write(snapshot, name);
    Snapshot_z80_free(snapshot);
    if (written != SNAPSHOT_Z80_OK)
    {
        return false;
    }

    Snapshot_Z80Result result = SNAPSHOT_Z80_OK;
    snapshot = Snapshot_read_from_file(name, &result);
    if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
    {
        Snapshot_z80_free(snapshot);
        return false;
    }

    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
    return true;
}

static void save_screenshot(const char* output_folder, int index, const char* path, int frame, bool last)
{
    char name[PATH_SIZE];
    const char* file_name = Paths_get_file_name(path);

    if (last)
    {
        snprintf(name, sizeof(name), "%s" PATHS_SEPARATOR_TEXT "%02d %s", output_folder, index, file_name);
    }
    else
    {
        snprintf(name, sizeof(name), "%s" PATHS_SEPARATOR_TEXT "%02d %s - %d", output_folder, index, file_name, frame);
    }

    char png_name[PATH_SIZE + 4];
    char text_name[PATH_SIZE + 4];
    snprintf(png_name, sizeof(png_name), "%s.png", name);
    snprintf(text_name, sizeof(text_name), "%s.txt", name);

    if (!save_png(png_name))
    {
        printf("    could not save %s\n", png_name);
    }

    save_text(text_name);
}

// Saves the disk of drive A in the output folder, and goes on with the saved file
static void save_and_insert_disk(const char* output_folder, int index, const char* path, int frame)
{
    const bool beta = disk_type == DISK_BETA;
    char name[PATH_SIZE];
    snprintf(name, sizeof(name), "%s" PATHS_SEPARATOR_TEXT "%02d %s.saved.%s", output_folder, index, Paths_get_file_name(path), beta ? "trd" : "dsk");

    const bool modified = beta ? WD_disks[0] != NULL && WD_disks[0]->modified : UPD_disks[0] != NULL && UPD_disks[0]->modified;
    uint8_t* data = NULL;
    size_t length = 0;
    if (!(beta ? WD_save_disk(0, name) : UPD_save_disk(0, name)) || File_read(name, SAVED_DISK_MAX, &data, &length) != FILE_READ_OK ||
        !(beta ? WD_insert_disk(0, name) : UPD_insert_disk(0, name)))
    {
        printf("    The disk could not be saved at frame %d\n", frame);
    }
    else
    {
        printf("    Saved disk: %s, %u bytes, CRC %08x\n", modified ? "changed" : "not changed", (unsigned)length, (unsigned)mz_crc32(MZ_CRC32_INIT, data, length));
    }

    free(data);
}

static bool insert_saved_tape(void)
{
    Tape_LoadResult result;
    Tape_Image* image = Tape_read_file(Tape_saver_file_name, &result);
    if (image == NULL)
    {
        return false;
    }

    Tape_insert(image);
    return true;
}

static void print_saved_tape(void)
{
    uint8_t* data = NULL;
    size_t length = 0;
    if (File_read(Tape_saver_file_name, SAVED_TAPE_MAX, &data, &length) != FILE_READ_OK)
    {
        printf("    Saved tape: nothing\n");
        return;
    }

    for (size_t index = 0; length - index > 2;)
    {
        const size_t block_length = bytes_read16(data + index);
        index += 2;
        if (length - index < block_length)
        {
            printf("    Saved tape: truncated\n");
            break;
        }

        printf("    Saved tape: flag %02x, %5u bytes, CRC %08x\n", data[index], (unsigned)block_length, (unsigned)mz_crc32(MZ_CRC32_INIT, data + index, block_length));
        index += block_length;
    }

    free(data);
}

static void press_keys(int frame, const Event* events, int event_count)
{
    memset(keyboard_rows, 0, sizeof(keyboard_rows));

    for (int i = 0; i < event_count; i++)
    {
        if (!events[i].shot && !events[i].reset && !events[i].bookmark && !events[i].cut && !events[i].look && !events[i].undo && !events[i].take_over && !events[i].insert_saved && !events[i].new_disk && !events[i].save_disk && frame >= events[i].frame && frame < events[i].frame + KEY_HOLD_FRAMES)
        {
            for (int row = 0; row < KEYBOARD_ROWS; row++)
            {
                keyboard_rows[row] |= events[i].rows[row];
            }
        }
    }
}

// Goes back to a state and emulates again up to the last frame of the test, with the same keys and resets
static void emulate_again(int state, uint32_t end_number, int frames, const Event* events, int event_count, bool forget)
{
    Spectrum_show_rewind(state); // It also draws it, which must not change anything
    for (int frame = frames - (int)(end_number - Rewind_get_frame_number(state)) + 1; frame <= frames; frame++)
    {
        for (int i = 0; i < event_count; i++)
        {
            if (events[i].reset && events[i].frame == frame)
            {
                Spectrum_reset();
            }
        }

        press_keys(frame, events, event_count);
        Keyboard_update();
        if (no_scroll)
        {
            Memory_write(SCR_CT_ADDRESS, 0xff);
        }

        Spectrum_set_throttle(false);
        Spectrum_update_throttling();
        Spectrum_emulate_frame();
        if (forget)
        {
            Rewind_frame();
        }
    }
}

// What the first disk has, also what was only written in part
static uint32_t disk_contents(void)
{
    mz_ulong crc = MZ_CRC32_INIT;
    if (disk_type == DISK_BETA && WD_disks[0] != NULL)
    {
        crc = mz_crc32(crc, WD_disks[0]->data, (size_t)WD_disks[0]->data_size);
    }

    if (disk_type == DISK_P3DOS && UPD_disks[0] != NULL)
    {
        for (int track = 0; track < UPD_MAX_TRACKS; track++)
        {
            for (int side = 0; side < UPD_MAX_SIDES; side++)
            {
                const UPD_Track* t = &UPD_disks[0]->tracks[track][side];
                for (int i = 0; i < t->sector_count; i++)
                {
                    const UPD_Sector* s = &t->sectors[i];
                    const uint8_t header[] = { s->c, s->h, s->r, s->n, s->st1, s->st2, s->copies };
                    crc = mz_crc32(crc, header, sizeof(header));
                    crc = mz_crc32(crc, s->data, s->data_length);
                }
            }
        }
    }

    return (uint32_t)crc;
}

static void check_rewind(int frames, const Event* events, int event_count)
{
    const uint32_t end_number = Rewind_frame_number;
    const int count = Rewind_count();
    printf("    Rewind: %d states, the oldest one %d frames ago\n", count, count > 0 ? (int)(end_number - Rewind_get_frame_number(0)) : 0);

    // Going back and returning to the present, which can be in the middle of a write to a disk
    if (Rewind_save_present())
    {
        const uint32_t contents = disk_contents();
        Machine_State* before = Machine_state_capture();
        Spectrum_show_rewind(count);
        Machine_State* after = Machine_state_capture();
        const char* different = before == NULL || after == NULL ? "memory" : disk_contents() != contents ? "disk" : different_part(before, after);
        printf("    Rewind to the present: %s%s\n", different != NULL ? different : "identical", different != NULL ? " DIFFERENT" : "");
        Machine_state_free(before);
        Machine_state_free(after);
        Rewind_forget_present();
    }

    if (count == 0)
    {
        return;
    }

    // The machine and the tape are the ones that the test left. The picture is from one of the last states, as the test doesn't draw them all
    Machine_State* end = Machine_state_capture();
    Tape_PlayerState end_tape;
    Tape_player_get_state(&end_tape);
    emulate_again(max(count - 2, 0), end_number, frames, events, event_count, false);
    const uint32_t end_picture = picture_checksum();

    int same = 0;
    uint32_t random = 1;
    for (int i = 0; i < REWIND_CHECKS; i++)
    {
        random = random * 1103515245 + 12345;
        const int state = i == 0 ? 0 : i == 1 ? count - 1 : i == REWIND_CHECKS - 1 ? count / 2 : (int)((random >> 8) % (uint32_t)count);
        const uint32_t number = Rewind_get_frame_number(state);
        emulate_again(state, end_number, frames, events, event_count, i == REWIND_CHECKS - 1);

        Machine_State* machine = Machine_state_capture();
        Tape_PlayerState tape;
        Tape_player_get_state(&tape);
        const char* different = machine == NULL || end == NULL ? "memory" : different_part(machine, end);
        if (different == NULL && !same_tape(&tape, &end_tape))
        {
            different = "tape";
        }
        if (different == NULL && end_number - number >= REWIND_PICTURE_FRAMES && picture_checksum() != end_picture)
        {
            different = "picture";
        }

        same += different == NULL;
        if (different != NULL)
        {
            printf("    Rewind to %u frames ago: %s DIFFERENT\n", end_number - number, different);
        }
        Machine_state_free(machine);
    }

    printf("    Rewind: %d of %d ends identical, %d states after going on from one\n", same, REWIND_CHECKS, Rewind_count());
    Machine_state_free(end);
}

static void run_test(int index, const ModelName* model, int frames, const char* path, const Event* events, int event_count, const char* output_folder)
{
    memset(&Settings_current, 0, sizeof(Settings_current));
    Settings_current.hardware.model_id = model->id;
    Settings_current.display.ulaplus = ulaplus;
    Settings_current.devices.ay_3_8912 = true;
    Settings_current.devices.tape_auto_start_stop = true;
    Settings_current.devices.tape_fast_loading = true;
    Settings_current.devices.tape_instant_loading = !no_instant;
    Settings_current.quirks = (Settings_Quirks){ .floating_bus = true, .snow = true, .flash_bug = true, .inves_border_snow = true };
    Settings_current.devices.joysticks[0].type = kempston ? JOYSTICK_TYPE_KEMPSTON : JOYSTICK_TYPE_NONE;
    memset(keyboard_rows, 0, sizeof(keyboard_rows));
    transcript_count = 0;

    Spectrum_init();

    const int64_t start = Platform_get_ticks();
    rzx_test = false;
    disk_type = DISK_NONE;

    if (!load_test(model, path))
    {
        printf("%02d FAILED TO LOAD  %s\n", index, path);
        Spectrum_clean_up();
        return;
    }

    if (resave && !resave_snapshot(output_folder, index, path))
    {
        printf("%02d FAILED TO RESAVE  %s\n", index, path);
        Spectrum_clean_up();
        return;
    }

    if (save_tape)
    {
        char name[PATH_SIZE];
        snprintf(name, sizeof(name), "%s" PATHS_SEPARATOR_TEXT "%02d %s.saved.tap", output_folder, index, Paths_get_file_name(path));
        remove(name);
        Tape_saver_set_file(name, true);
    }

    char rzx_name[PATH_SIZE];
    rzx_file_name(rzx_name, sizeof(rzx_name), output_folder, index, path);
    if (record)
    {
        const Rzx_Result started = Rzx_record_start(rzx_name);
        if (started != RZX_OK)
        {
            printf("%02d FAILED TO RECORD (error %d)  %s\n", index, (int)started, path);
            Spectrum_clean_up();
            return;
        }
    }

    for (int frame = 1; frame <= frames; frame++)
    {
        for (int i = 0; i < event_count; i++)
        {
            if (events[i].reset && events[i].frame == frame)
            {
                Spectrum_reset();
            }

            if (events[i].bookmark && events[i].frame == frame)
            {
                Rzx_record_bookmark();
            }

            if (events[i].cut && events[i].frame == frame)
            {
                cut_recording(events[i].cut_frame);
            }

            if (events[i].look && events[i].frame == frame)
            {
                look_back(events[i].cut_frame);
            }

            if (events[i].undo && events[i].frame == frame)
            {
                undo_cut();
            }

            if (events[i].insert_saved && events[i].frame == frame && !insert_saved_tape())
            {
                printf("    The saved tape could not be inserted at frame %d\n", frame);
            }

            if (events[i].new_disk && events[i].frame == frame && !(disk_type == DISK_BETA ? WD_insert_empty_disk(0) : UPD_insert_empty_disk(0)))
            {
                printf("    The empty disk could not be inserted at frame %d\n", frame);
            }

            if (events[i].save_disk && events[i].frame == frame)
            {
                save_and_insert_disk(output_folder, index, path, frame);
            }

            if (events[i].take_over && events[i].frame == frame && Rzx_playing && Rzx_record_start(rzx_name) == RZX_OK)
            {
                printf("    RZX taken over at frame %u of %u\n", Rzx_frames_played, Rzx_frames_total);
                record = true;
            }
        }

        press_keys(frame, events, event_count);

        // In the emulator the joystick update sends the keyboard to the ULA every frame
        Keyboard_update();

        if (no_scroll)
        {
            Memory_write(SCR_CT_ADDRESS, 0xff);
        }

        Spectrum_set_throttle(Tape_player_is_fast_loading());
        Spectrum_emulate_frame();
        Spectrum_update_throttling();

        if (go_back)
        {
            Rewind_frame();
        }

        if (save_tape && Tape_saver_write() == TAPE_SAVER_ERR_WRITE)
        {
            printf("    The saved tape could not be written\n");
        }

        if (disk_type != DISK_NONE)
        {
            update_disk_activity(frame);
        }

        if (rzx_test && !Rzx_playing && !Rzx_recording)
        {
            frames = frame;
        }

        if (frame % TRANSCRIPT_FRAMES == 0)
        {
            update_transcript();
        }

        for (int i = 0; i < event_count; i++)
        {
            if (events[i].shot && events[i].frame == frame)
            {
                save_screenshot(output_folder, index, path, frame, false);
            }
        }
    }

    // The time of the emulation, without saving the results
    const double seconds = (double)(Platform_get_ticks() - start) / PLATFORM_TICKS_PER_SECOND;

    update_transcript();
    save_screenshot(output_folder, index, path, frames, true);
    save_transcript(output_folder, index, path);
    if (go_back)
    {
        check_rewind(frames, events, event_count);
    }
    if (rzx_test && !record)
    {
        print_rzx_end();
        if (seek)
        {
            check_seeks(path);
        }
    }

    if (save_tape)
    {
        print_saved_tape();
    }

    if (disk_type != DISK_NONE)
    {
        printf("    Disk: drive busy %d frames, last track %d, checksum %016llx\n", disk_activity.busy_frames, disk_activity.max_track, (unsigned long long)disk_activity.checksum);
    }

    if (record)
    {
        const bool recording = Rzx_recording;
        Snapshot_Z80* recorded = Snapshot_z80_capture();
        const Rzx_Result written = Rzx_record_stop();
        if (!recording)
        {
            printf("    RZX recording stopped by the core: error %d\n", (int)Rzx_record_stop_reason);
        }
        else if (written != RZX_OK)
        {
            printf("    RZX not written: error %d\n", (int)written);
        }
        else if (recorded != NULL)
        {
            check_recording(rzx_name, recorded);
        }
        Snapshot_z80_free(recorded);
    }
    printf("%02d %-8s %6d frames %5.1f s %6.0f fps  PC %04x  %s\n", index, Model_current->name, frames, seconds, seconds > 0 ? frames / seconds : 0.0, Z80_registers.pc.w, path);

    Spectrum_clean_up();
}

int main(int argc, char** argv)
{
    if (argc != 4)
    {
        printf("Usage: test_runner <list file> <tests folder> <output folder>\n");
        return 1;
    }

    FILE* list = Platform_open_file(argv[1], "r");
    if (list == NULL)
    {
        printf("The list %s could not be opened\n", argv[1]);
        return 1;
    }

    transcript = malloc(sizeof(*transcript) * TRANSCRIPT_LINES);
    if (transcript == NULL)
    {
        fclose(list);
        return 1;
    }

    Platform_create_folder(argv[3]);

    char line[LINE_SIZE];
    int index = 0;
    int line_number = 0;

    while (fgets(line, sizeof(line), list) != NULL)
    {
        line_number++;

        // The UTF-8 BOM of the first line
        if (line_number == 1 && memcmp(line, "\xef\xbb\xbf", 3) == 0)
        {
            memmove(line, line + 3, strlen(line + 3) + 1);
        }

        char* text = trim(line);
        if (*text == '\0' || *text == '#')
        {
            continue;
        }

        char* fields[4] = { NULL, NULL, NULL, "" };
        int field_count = 0;

        for (char* field = text; field != NULL && field_count < 4; field_count++)
        {
            char* separator = strchr(field, '|');
            if (separator != NULL)
            {
                *separator = '\0';
            }

            fields[field_count] = trim(field);
            field = separator != NULL ? separator + 1 : NULL;
        }

        Event events[MAX_EVENTS];
        no_scroll = false;
        kempston = false;
        ulaplus = false;
        no_instant = false;
        resave = false;
        resave_sna = false;
        custom_rom = false;
        record = false;
        seek = false;
        finish = false;
        go_back = false;
        save_tape = false;
        const ModelName* model = field_count >= 3 ? find_model(fields[0]) : NULL;
        const int frames = field_count >= 3 ? atoi(fields[1]) : 0;
        const int event_count = parse_events(fields[3], events);

        if (model == NULL || frames <= 0 || event_count < 0)
        {
            printf("Line %d is not valid\n", line_number);
            continue;
        }

        // The lists use the separator of Windows
        for (char* c = fields[2]; *c != '\0'; c++)
        {
            if (*c == '\\')
            {
                *c = PATHS_SEPARATOR;
            }
        }

        char path[PATH_SIZE];
        snprintf(path, sizeof(path), "%s" PATHS_SEPARATOR_TEXT "%s", argv[2], fields[2]);

        run_test(++index, model, frames, path, events, event_count, argv[3]);
    }

    fclose(list);
    free(transcript);
    return 0;
}
