#include "main.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "spectrum.h"
#include "wd_1793.h"
#include "display.h"
#include "audio.h"
#include "keyboard.h"
#include "app.h"
#include "snapshot.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_window_notification.h"
#include "ui_window_error.h"
#include "ui_window_debugger.h"
#include "ui_window_tape_manager.h"
#include "ui_actions.h"
#include "ui_text.h"
#include "glad/gl.h"
#include "str.h"
#include "jobs.h"
#include "settings.h"
#include "models.h"
#include "tape_player.h"
#include "kempston_mouse.h"
#include "u_pd_765_a.h"
#include "game_controller.h"
#include "paths.h"
#include "platform.h"
#include "main_internal.h"
#include "measure.h"
#include "rzx.h"
#include "rewind.h"
#include "debugger.h"
#include "debug_server.h"
#include "screenshot.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define FRAME_START_SPIN_MILLISECONDS 18
#define THROTTLED_RENDER_MILLISECONDS 20

#define MESSAGE_SNAPSHOT_NOT_LOADED   UI_TEXT_ICON_WARNING " Snapshot not loaded."
#define MESSAGE_SNAPSHOT_NOT_SAVED    UI_TEXT_ICON_WARNING " Snapshot not saved."
#define MESSAGE_CONVERTING_TAPE       UI_TEXT_ICON_TAPE " Converting the tape." UI_TEXT_DETAIL "The recording is turned into blocks."
#define MESSAGE_RZX_NOT_LOADED        UI_TEXT_ICON_WARNING " Recording not loaded."
#define TAPE_WAIT_DRAWN_FRAMES        5

// The reading or the writing of a snapshot, or the reading of a recording
typedef struct
{
    char* file_name;
    Snapshot_Z80* snapshot;
    Snapshot_Z80Result snapshot_result;
    Rzx_Recording* recording;
    Rzx_Result rzx_result;
} FileJob;

bool Main_paused = false;
bool Main_paused_before_debugger = false;
float Main_frame_time = 0.0f;

static Platform_Thread* thread = NULL;
static Platform_Atomic thread_running; // Written by the window thread, read by the emulation thread
static bool reset_request = false;
static Snapshot_Z80* snapshot_ready = NULL;
static Rzx_Recording* rzx_ready = NULL;
static bool debugger_stop_request = false;
static bool sound_waits_for_frame = false; // A step of the debugger

#pragma region Messages
// Returned strings are literals: the notification window keeps the pointer, not a copy
static const char* snapshot_result_message(bool load, Snapshot_Z80Result result)
{
    if (load)
    {
        switch (result)
        {
            case SNAPSHOT_Z80_ERR_OPEN:                return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The file could not be opened.";
            case SNAPSHOT_Z80_ERR_READ:                return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The file could not be read.";
            case SNAPSHOT_Z80_ERR_NO_MEMORY:           return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "Not enough memory.";
            case SNAPSHOT_Z80_ERR_TOO_BIG:             return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The file is too big.";
            case SNAPSHOT_Z80_ERR_TRUNCATED:           return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The file is truncated.";
            case SNAPSHOT_Z80_ERR_BAD_HEADER:          return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The header is not valid.";
            case SNAPSHOT_Z80_ERR_BAD_DATA:            return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The memory data is corrupted.";
            case SNAPSHOT_Z80_ERR_MISSING_PAGE:        return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "A memory page is missing.";
            case SNAPSHOT_Z80_ERR_UNSUPPORTED_MACHINE: return MESSAGE_SNAPSHOT_NOT_LOADED UI_TEXT_DETAIL "The machine is not supported.";
            default:                                   return MESSAGE_SNAPSHOT_NOT_LOADED;
        }
    }

    switch (result)
    {
        case SNAPSHOT_Z80_ERR_OPEN:         return MESSAGE_SNAPSHOT_NOT_SAVED UI_TEXT_DETAIL "The file could not be created.";
        case SNAPSHOT_Z80_ERR_WRITE:        return MESSAGE_SNAPSHOT_NOT_SAVED UI_TEXT_DETAIL "The file could not be written.";
        case SNAPSHOT_Z80_ERR_NO_MEMORY:    return MESSAGE_SNAPSHOT_NOT_SAVED UI_TEXT_DETAIL "Not enough memory.";
        case SNAPSHOT_Z80_ERR_STACK_IN_ROM: return MESSAGE_SNAPSHOT_NOT_SAVED UI_TEXT_DETAIL "The stack is in the ROM: save it as .z80.";
        case SNAPSHOT_Z80_ERR_TOO_MUCH_RAM: return MESSAGE_SNAPSHOT_NOT_SAVED UI_TEXT_DETAIL "A .sna can't hold 256K: save it as .z80.";
        default:                            return MESSAGE_SNAPSHOT_NOT_SAVED;
    }
}

static const char* rzx_result_message(Rzx_Result result)
{
    switch (result)
    {
        case RZX_ERR_OPEN:              return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "The file could not be opened.";
        case RZX_ERR_READ:              return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "The file could not be read.";
        case RZX_ERR_TOO_BIG:           return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "The file is too big.";
        case RZX_ERR_NO_MEMORY:         return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "Not enough memory.";
        case RZX_ERR_BAD_HEADER:        return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "The header is not valid.";
        case RZX_ERR_BAD_DATA:          return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "The data is corrupted.";
        case RZX_ERR_ENCRYPTED:         return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "The recording is encrypted.";
        case RZX_ERR_EXTERNAL_SNAPSHOT: return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "Its snapshot is in another file.";
        case RZX_ERR_SNAPSHOT:          return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "Its snapshot could not be read.";
        case RZX_ERR_NO_INPUT:          return MESSAGE_RZX_NOT_LOADED UI_TEXT_DETAIL "It has no input recording.";
        default:                        return MESSAGE_RZX_NOT_LOADED;
    }
}

#pragma endregion

#pragma region Loading and saving files
static void free_file_job(FileJob* job)
{
    Snapshot_z80_free(job->snapshot);
    Rzx_free(job->recording);
    free(job->file_name);
    free(job);
}

static FileJob* new_file_job(const char* file_name)
{
    FileJob* job = calloc(1, sizeof(FileJob));
    if (job == NULL)
    {
        return NULL;
    }

    job->file_name = string_copy(file_name);
    if (job->file_name == NULL)
    {
        free_file_job(job);
        return NULL;
    }

    return job;
}

static void rzx_load_work(void* data)
{
    FileJob* job = data;
    job->recording = Rzx_read_from_file(job->file_name, &job->rzx_result);
}

static void rzx_load_done(void* data, bool completed)
{
    FileJob* job = data;

    if (completed && job->recording != NULL)
    {
        Rzx_free(rzx_ready);
        rzx_ready = job->recording;
        job->recording = NULL;
        Main_set_rzx_name(job->file_name);
    }
    else if (completed)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, rzx_result_message(job->rzx_result));
    }

    free_file_job(job);
}

static void snapshot_load_work(void* data)
{
    FileJob* job = data;

    job->snapshot = Snapshot_read_from_file(job->file_name, &job->snapshot_result);
}

static void snapshot_load_done(void* data, bool completed)
{
    FileJob* job = data;

    if (completed && job->snapshot != NULL)
    {
        Snapshot_z80_free(snapshot_ready);
        snapshot_ready = job->snapshot;
        job->snapshot = NULL;
    }
    else if (completed)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, snapshot_result_message(true, job->snapshot_result));
    }

    free_file_job(job);
}

static void snapshot_save_work(void* data)
{
    FileJob* job = data;
    if (Paths_has_file_extension(job->file_name, "sna"))
    {
        job->snapshot_result = Snapshot_sna_write(job->snapshot, job->file_name);
    }
    else
    {
        job->snapshot_result = Snapshot_z80_write(job->snapshot, job->file_name);
    }
}

static void snapshot_save_done(void* data, bool completed)
{
    FileJob* job = data;

    if (completed && job->snapshot_result != SNAPSHOT_Z80_OK)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, snapshot_result_message(false, job->snapshot_result));
        UI_action_save_failed();
    }

    free_file_job(job);
}
#pragma endregion

#pragma region Emulation thread
static inline void process_requests(void)
{
    if (rzx_ready != NULL)
    {
        Main_start_rzx_playback(rzx_ready);
        rzx_ready = NULL;
    }

    if (snapshot_ready != NULL)
    {
        Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
        Snapshot_z80_keep_custom_model(snapshot_ready);
        Snapshot_z80_apply(snapshot_ready);
        Snapshot_z80_free(snapshot_ready);
        snapshot_ready = NULL;
        Main_run_new_machine();
    }

    if (reset_request)
    {
        Spectrum_reset();
        Main_run_new_machine();
        reset_request = false;
    }
}

static void set_ui_viewport(bool ui_detached)
{
    if (ui_detached)
    {
        UI_set_viewport(App_ui_window_width, App_ui_window_height, App_ui_window_scale);
    }
    else
    {
        UI_set_viewport((int)Display_viewport_width, (int)Display_viewport_height, App_main_window_scale);
    }
}

static inline void render_frame(void)
{
    const bool ui_detached = Settings_current.windows.ui_detached; // It can change while the UI is processed

    const bool has_stopped_frame = UI_window_debugger_has_stopped_frame();
    Display_in_thread_render(has_stopped_frame);
    Screenshot_frame();
    if (has_stopped_frame)
    {
        Display_render_beam();
    }
    set_ui_viewport(ui_detached);

    if (ui_detached)
    {
        glFlush();
        Display_start_ui_window(UI_theme_current->UI_BACKGROUND_COLOR);
    }

    UI_render();

    if (ui_detached)
    {
        Display_show_ui_window();
    }
}

static inline void wait_for_next_frame(int64_t spin_start_tick)
{
    while (Platform_atomic_load(&thread_running))
    {
        Debug_server_update(); // DeZog asks for many things, one after the other

        if (Audio_take_next_frame_request())
        {
            break;
        }

        if (Platform_get_ticks() < spin_start_tick)
        {
            Platform_wait_briefly();
        }
        else
        {
            Platform_pause_cpu();
        }
    }
}

// It only waits if the driver doesn't wait for the monitor, or if the window is shown at another rate (something covers it)
static void wait_for_audio_queue(void)
{
    while (Platform_atomic_load(&thread_running) && Audio_is_queue_full())
    {
        Platform_wait_briefly();
    }
}

static void start_display_and_ui(void)
{
    Display_lock();
    Display_in_thread_init();
    set_ui_viewport(Settings_current.windows.ui_detached); // Some windows are placed when they open
    UI_init();
    if (Model_rom_error.result != MODEL_ROM_OK)
    {
        UI_action_show_rom_error(); // The custom model of the settings, in Spectrum_init
    }
    UI_action_show_divmmc_error();
    if (!Debug_server_init())
    {
        UI_window_error_show("The port for DeZog can't be used. Another program may be using it.");
    }
    Display_unlock();
}

static void stop_display_and_ui(void)
{
    Debug_server_clean_up();

    Display_lock();
    UI_clean_up();
    Display_in_thread_clean_up();
    Display_unlock();
}

static void process_debugger_stop_request(void)
{
    // Not in the action: the menu that it closes had paused the emulation, and it resumes it
    if (debugger_stop_request)
    {
        debugger_stop_request = false;
        if (!Main_paused) // Otherwise it stays as the user paused it, also when the debugger is closed
        {
            Debugger_stop();
            Main_set_paused(true);
        }
    }
}

// False if the debugger has stopped it. frame_in_progress: in the middle of a frame
static bool emulate_frame(bool* frame_in_progress)
{
    if (Rzx_playback_at_end)
    {
        (void)Spectrum_seek_rzx(0, 0);
    }

    if (!*frame_in_progress)
    {
        Keyboard_type_frame();
    }
    Spectrum_prepare_run_ahead(Settings_current.display.run_ahead);

    *frame_in_progress = !Spectrum_emulate_frame();
    if (!*frame_in_progress)
    {
        if (sound_waits_for_frame)
        {
            sound_waits_for_frame = false;
            Audio_set_paused(false);
        }
        Rewind_frame();
        Main_update_rzx_end();
        Spectrum_run_ahead();
    }

    if (Debugger_stopped)
    {
        Main_set_paused(true);
        UI_window_debugger_show();
    }

    if (WD_led)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_FLOPPY_BETA, NULL);
    }

    if (UPD_led)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_FLOPPY_PLUS3, NULL);
    }

    if (Tape_player_is_playing)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_TAPE, NULL);
    }

    return !Debugger_stopped;
}

static void update_notices(bool paused)
{
    Main_notify_rzx_playback();
    Main_notify_rzx_recording(); // After it, as closing a recording can also write it
    Main_update_rzx_autosave(paused);
    UI_action_update_tape_saving();
    UI_action_update_disks();
    UI_action_update_magic_button();

    if (UI_window_tape_manager_is_converting())
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_CONVERTING_TAPE);
    }
}

// True if it's synchronized with the monitor
static bool show_frame(bool throttled, int64_t frame_start_tick, int64_t* last_render_tick)
{
    const bool rendered = !throttled || frame_start_tick - *last_render_tick >= PLATFORM_TICKS_PER_MILLISECOND * THROTTLED_RENDER_MILLISECONDS;

    Display_lock();

    if (rendered)
    {
        render_frame();
        *last_render_tick = frame_start_tick;
    }

    const int64_t frame_ready_tick = Platform_get_ticks();
    Main_frame_time = (float)(frame_ready_tick - frame_start_tick) / (float)PLATFORM_TICKS_PER_MILLISECOND;

    // In full screen at 50 Hz the monitor sets the pace, otherwise the audio device
    const bool synchronized = rendered && Display_show_main_window(!throttled);
    Display_unlock();
    Audio_set_queue_enabled(synchronized);

    if (throttled)
    {
        Measure_skip();
    }
    else
    {
        Measure_frame(Settings_current.display.full_screen, synchronized, frame_start_tick, frame_ready_tick);
    }

    return synchronized;
}

static void thread_run(void* data)
{
    (void)data;

    int64_t last_render_tick = 0;
    int tape_wait_frames = 0;
    bool frame_in_progress = false; // The debugger stopped in the middle

    start_display_and_ui();

    while (Platform_atomic_load(&thread_running))
    {
        const int64_t frame_start_tick = Platform_get_ticks();
        const int64_t frame_start_spin_tick = frame_start_tick + PLATFORM_TICKS_PER_MILLISECOND * FRAME_START_SPIN_MILLISECONDS;

        Spectrum_set_throttle(UI_is_shortcut_held(SHORTCUTS_ACTION_FAST_FORWARD) || Tape_player_is_fast_loading());

        process_requests();
        Debug_server_update();

        // Also while paused, so a disconnected controller is still detected and the HID reports don't pile up
        Game_controller_frame();
        Kempston_mouse_frame();

        Main_update_rewind();
        Main_update_rzx_seek();
        Main_update_rzx_key_wait();

        process_debugger_stop_request();

        // While a tape is converted, it's paused once the Spectrum waits for it and its screen is drawn
        tape_wait_frames = UI_window_tape_manager_is_waiting() ? tape_wait_frames + 1 : 0;
        bool paused = Main_paused || tape_wait_frames > TAPE_WAIT_DRAWN_FRAMES;

        if (!paused)
        {
            paused = !emulate_frame(&frame_in_progress);
        }

        update_notices(paused);

        // While throttled the frames run back to back: render about 60 times per second, not after each one
        const bool throttled = (!paused && Spectrum_throttle) || Main_rzx_seeking;
        const bool synchronized = show_frame(throttled, frame_start_tick, &last_render_tick);

        if ((!paused && Spectrum_update_throttling()) || Main_rzx_seeking)
        {
            continue;
        }

        if (synchronized)
        {
            wait_for_audio_queue();
        }
        else
        {
            wait_for_next_frame(frame_start_spin_tick);
        }
    }

    stop_display_and_ui();
}
#pragma endregion

#pragma region Start and end
bool Main_init(void)
{
    if (!Display_init() || !Audio_init())
    {
        return false;
    }

    Game_controller_init();

    Spectrum_init();
    Rzx_playback_stays_open = true;

    return true;
}

void Main_clean_up(void)
{
    Rzx_free(rzx_ready);
    rzx_ready = NULL;

    Spectrum_clean_up();

    Game_controller_clean_up();

    Audio_clean_up();
}
#pragma endregion

#pragma region Requests of the UI
void Main_reset(void)
{
    reset_request = true;
}

void Main_load_snapshot(const char* file_name)
{
    FileJob* job = new_file_job(file_name);
    if (job == NULL)
    {
        return;
    }

    Jobs_run(snapshot_load_work, snapshot_load_done, job);
}

void Main_save_snapshot(const char* file_name)
{
    FileJob* job = new_file_job(file_name);
    if (job == NULL)
    {
        return;
    }

    job->snapshot = Snapshot_z80_capture();
    if (job->snapshot == NULL)
    {
        free_file_job(job);
        return;
    }

    Jobs_run_save(snapshot_save_work, snapshot_save_done, job);
}

void Main_play_rzx(const char* file_name)
{
    FileJob* job = new_file_job(file_name);
    if (job == NULL)
    {
        return;
    }

    Jobs_run(rzx_load_work, rzx_load_done, job);
}

#pragma endregion

#pragma region Start and stop of the thread
bool Main_start(void)
{
    // The emulation can go on with the normal priority
    if (!Platform_raise_priority())
    {
        UI_window_error_show("Error setting priority class");
    }

    // Set before the thread starts: the window can be closed while the thread is still creating the display and the UI
    Platform_atomic_store(&thread_running, true);

    thread = Platform_thread_start(thread_run, NULL);
    if (thread == NULL)
    {
        return App_show_error("Error starting render thread");
    }

    return true;
}

void Main_stop(void)
{
    Platform_atomic_store(&thread_running, false);

    Platform_thread_wait_from_window(thread);
    thread = NULL;
}
#pragma endregion

#pragma region Pause and debugger
void Main_stop_in_debugger(void)
{
    debugger_stop_request = true;
}

void Main_run_debugger(void)
{
    Spectrum_save_step();
    Main_paused = false;
    sound_waits_for_frame = true;
}

void Main_set_paused(bool paused)
{
    // Whatever resumes the emulation also takes it out of the debugger's stop
    if (!paused && Debugger_stopped)
    {
        Spectrum_save_step();
        Debugger_continue();
    }

    // The stops of the debugger that come after another pause don't change whose it was
    if (!paused || !Debugger_stopped)
    {
        Main_paused_before_debugger = paused;
    }

    sound_waits_for_frame = false;
    Main_paused = paused;
    Audio_set_paused(paused);
}

void Main_run_new_machine(void)
{
    Rewind_forget_steps();
    Debugger_continue();
    Main_set_paused(false);
}
#pragma endregion
