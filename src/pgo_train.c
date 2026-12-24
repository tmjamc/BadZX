#include "pgo_train.h"

// Each line of the list is "model | frames | file | speed", the file relative to the base folder (a path inside a zip
// works too). Empty lines and lines starting with # are ignored. The list is ANSI, like the paths of BadZX.
//   model: 16k, 48k, 128k, plus2, plus2a, plus3, inves or pentagon. A .z80 or .sna file uses its own model.
//   speed: of a tape, optional: normal, fast (the default) or fastest. A tape is loaded with the LOAD "" snapshot of
//          the model, starts and stops on its own, and the emulator throttles while it loads fast, as in the app.
// The settings are the defaults (never read nor saved), the frames run as fast as possible, and the audio device is
// opened but paused, so the mixer and the resampler run as in the app without any sound. The progress goes to the
// standard output if it's redirected, otherwise to the console the program was started from, if there is one. PowerShell
// doesn't wait for a GUI program: pipe its output (| Out-Default) to wait for it and see the progress.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "settings.h"
#include "paths.h"
#include "audio.h"
#include "keyboard.h"
#include "spectrum.h"
#include "models.h"
#include "snapshot.h"
#include "tape.h"
#include "tape_player.h"
#include "resources.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define LINE_SIZE   2048
#define FIELD_COUNT 4

typedef enum
{
    SPEED_NORMAL,
    SPEED_FAST,
    SPEED_FASTEST
} Speed;

typedef struct
{
    const char* name;
    Model_Id id;
    int tape_resource_id;
} ModelName;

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

static const char* const SPEED_NAMES[] = { "normal", "fast", "fastest" };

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

// Returns -1 if the name isn't a speed. No name is Fast
static int find_speed(const char* name)
{
    if (*name == '\0')
    {
        return SPEED_FAST;
    }

    for (int i = 0; i < (int)(sizeof(SPEED_NAMES) / sizeof(SPEED_NAMES[0])); i++)
    {
        if (_stricmp(SPEED_NAMES[i], name) == 0)
        {
            return i;
        }
    }

    return -1;
}

static bool load_file(const ModelName* model, const char* path)
{
    if (Paths_has_file_extension(path, "tap") || Paths_has_file_extension(path, "tzx"))
    {
        Tape_LoadResult result;
        Tape_Image* image = Tape_read_file(path, &result);
        if (image == NULL)
        {
            return false;
        }

        Tape_insert(image);

        if (!Snapshot_z80_apply_resource(model->tape_resource_id, Model_get_info(model->id)))
        {
            return false;
        }

        Tape_player_play(true);
        return true;
    }

    Snapshot_Z80Result result = SNAPSHOT_Z80_OK;
    Snapshot_Z80* snapshot = NULL;

    if (Paths_has_file_extension(path, "z80"))
    {
        snapshot = Snapshot_z80_read_from_file(path, &result);
    }
    else if (Paths_has_file_extension(path, "sna"))
    {
        snapshot = Snapshot_sna_read_from_file(path, &result);
    }
    else if (Paths_has_file_extension(path, "szx"))
    {
        snapshot = Snapshot_szx_read_from_file(path, &result);
    }
    else if (Paths_has_file_extension(path, "sp"))
    {
        snapshot = Snapshot_sp_read_from_file(path, &result);
    }
    else if (Paths_has_file_extension(path, "sem"))
    {
        snapshot = Snapshot_sem_read_from_file(path, &result);
    }

    if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
    {
        Snapshot_z80_free(snapshot);
        return false;
    }

    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
    return true;
}

// The frame loop of the emulation thread (main.c), without the pacing, the controllers and the rendering
static bool run_line(int index, const ModelName* model, int frames, Speed speed, const char* path)
{
    Settings_reset_to_defaults();
    Settings_current.hardware.model_id = model->id;
    Settings_current.devices.tape_auto_start_stop = true;
    Settings_current.devices.tape_fast_loading = speed != SPEED_NORMAL;
    Settings_current.devices.tape_instant_loading = speed == SPEED_FASTEST;

    Spectrum_init();

    const DWORD start = GetTickCount();

    if (!load_file(model, path))
    {
        printf("%02d FAILED TO LOAD  %s\n", index, path);
        Spectrum_clean_up();
        return false;
    }

    // The last frame with the tape playing, to choose the number of frames of a tape in the list
    int tape_frames = 0;

    for (int frame = 1; frame <= frames; frame++)
    {
        Keyboard_update();
        Spectrum_set_throttle(Tape_player_is_fast_loading());
        Spectrum_emulate_frame();
        Spectrum_update_throttling();

        if (Tape_player_is_playing)
        {
            tape_frames = frame;
        }
    }

    const double seconds = (GetTickCount() - start) / 1000.0;
    printf("%02d %-20s %6d frames %6.1f s  tape %6d frames  %s\n", index, Model_current->name, frames, seconds, tape_frames, path);
    fflush(stdout);

    Spectrum_clean_up();
    return true;
}

int Pgo_train_run(const char* list_file, const char* base_folder)
{
    // A GUI application has no console of its own: unless the output goes to a file or a pipe, it goes to the console it was
    // started from (a console handle inherited from it can't be written without attaching to it)
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    const DWORD output_type = (output == NULL || output == INVALID_HANDLE_VALUE) ? FILE_TYPE_UNKNOWN : GetFileType(output);
    if (output_type != FILE_TYPE_DISK && output_type != FILE_TYPE_PIPE && AttachConsole(ATTACH_PARENT_PROCESS))
    {
        freopen("CONOUT$", "w", stdout);
    }

    FILE* list = fopen(list_file, "r");
    if (list == NULL)
    {
        printf("The list %s could not be opened\n", list_file);
        return 1;
    }

    if (!Audio_init())
    {
        fclose(list);
        return 1;
    }

    Audio_set_paused(true);

    char line[LINE_SIZE];
    int index = 0;
    int line_number = 0;
    int exit_code = 0;
    const DWORD start = GetTickCount();

    while (fgets(line, sizeof(line), list) != NULL)
    {
        line_number++;

        char* text = trim(line);
        if (*text == '\0' || *text == '#')
        {
            continue;
        }

        char* fields[FIELD_COUNT] = { NULL, NULL, NULL, "" };
        int field_count = 0;

        for (char* field = text; field != NULL && field_count < FIELD_COUNT; field_count++)
        {
            char* separator = strchr(field, '|');
            if (separator != NULL)
            {
                *separator = '\0';
            }

            fields[field_count] = trim(field);
            field = separator != NULL ? separator + 1 : NULL;
        }

        const ModelName* model = field_count >= 3 ? find_model(fields[0]) : NULL;
        const int frames = field_count >= 3 ? atoi(fields[1]) : 0;
        const int speed = find_speed(fields[3]);

        if (model == NULL || frames <= 0 || speed < 0)
        {
            printf("Line %d is not valid\n", line_number);
            exit_code = 1;
            continue;
        }

        char path[MAX_PATH];
        snprintf(path, sizeof(path), "%s\\%s", base_folder, fields[2]);

        if (!run_line(++index, model, frames, (Speed)speed, path))
        {
            exit_code = 1;
        }
    }

    printf("Done in %.1f s\n", (GetTickCount() - start) / 1000.0);
    fflush(stdout);

    fclose(list);
    Audio_clean_up();
    return exit_code;
}
