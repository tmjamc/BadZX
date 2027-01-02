#include "pgo_train.h"

// Each line of the list is "model | frames | file | speed", the file relative to the base folder (a path inside a zip
// works too). Empty lines and lines starting with # are ignored. The list is UTF-8.
//   model: 16k, 48k, 128k, plus2, plus2a, plus3, inves, pentagon or scorpion. A .z80 or .sna file uses its own model.
//   speed: of a tape, optional: normal, fast (the default) or fastest. A tape is loaded with the LOAD "" snapshot of
//          the model, starts and stops on its own, and the emulator throttles while it loads fast, as in the app.
// The settings are the defaults (never read nor saved), the frames run as fast as possible, and the audio device is
// opened but paused, so the mixer and the resampler run as in the app without any sound. The progress goes to the
// standard output if it's redirected, otherwise to the console the program was started from, if there is one. PowerShell
// doesn't wait for a GUI program: pipe its output (| Out-Default) to wait for it and see the progress.

#include <stdio.h>
#include <string.h>
#include "compiler.h"
#include "settings.h"
#include "platform.h"
#include "audio.h"
#include "keyboard.h"
#include "spectrum.h"
#include "models.h"
#include "tape_player.h"
#include "test_list.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

typedef enum
{
    SPEED_NORMAL,
    SPEED_FAST,
    SPEED_FASTEST
} Speed;

static const char* const SPEED_NAMES[] = { "normal", "fast", "fastest" };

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

// The frame loop of the emulation thread (main.c), without the pacing, the controllers and the rendering
static bool run_line(int index, const Test_ListModel* model, int frames, Speed speed, const char* path)
{
    Settings_reset_to_defaults();
    Settings_current.hardware.model_id = model->id;
    Settings_current.devices.tape_auto_start_stop = true;
    Settings_current.devices.tape_fast_loading = speed != SPEED_NORMAL;
    Settings_current.devices.tape_instant_loading = speed == SPEED_FASTEST;

    Spectrum_init();

    const int64_t start = Platform_get_ticks();

    if (!Test_list_load_file(model, path))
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

    const double seconds = (double)(Platform_get_ticks() - start) / PLATFORM_TICKS_PER_SECOND;
    printf("%02d %-20s %6d frames %6.1f s  tape %6d frames  %s\n", index, Model_current->name, frames, seconds, tape_frames, path);
    fflush(stdout);

    Spectrum_clean_up();
    return true;
}

int Pgo_train_run(const char* list_file, const char* base_folder)
{
    Platform_attach_console();

    Test_List list;
    if (!Test_list_open(&list, list_file, base_folder))
    {
        return 1;
    }

    if (!Audio_init())
    {
        Test_list_close(&list);
        return 1;
    }

    Audio_set_paused(true);

    Test_ListEntry entry;
    int index = 0;
    int exit_code = 0;
    const int64_t start = Platform_get_ticks();

    while (Test_list_read(&list, &entry))
    {
        const int speed = find_speed(entry.options);

        if (entry.model == NULL || speed < 0)
        {
            printf("Line %d is not valid\n", list.line_number);
            exit_code = 1;
            continue;
        }

        if (!run_line(++index, entry.model, entry.frames, (Speed)speed, entry.path))
        {
            exit_code = 1;
        }
    }

    printf("Done in %.1f s\n", (double)(Platform_get_ticks() - start) / PLATFORM_TICKS_PER_SECOND);
    fflush(stdout);

    Test_list_close(&list);
    Audio_clean_up();
    return exit_code;
}
