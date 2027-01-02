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
#include "ui_window_confirm.h"
#include "ui_window_debugger.h"
#include "ui_window_rzx_manager.h"
#include "ui_window_tape_manager.h"
#include "ui_actions.h"
#include "ui_text.h"
#include "glad/gl.h"
#include "str.h"
#include "jobs.h"
#include "settings.h"
#include "models.h"
#include "tape_player.h"
#include "tape_saver.h"
#include "joystick.h"
#include "kempston_mouse.h"
#include "u_pd_765_a.h"
#include "game_controller.h"
#include "paths.h"
#include "platform.h"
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
#define MESSAGE_RZX_NOT_FINISHED      UI_TEXT_ICON_WARNING " Small copy not saved."
#define MESSAGE_RZX_NOT_STARTED       UI_TEXT_ICON_WARNING " Recording not started."
#define MESSAGE_NOT_REWOUND           UI_TEXT_ICON_REWIND " Can't rewind now."
#define FRAMES_PER_SECOND             50
#define TAPE_WAIT_DRAWN_FRAMES        5
#define RZX_SEEK_MILLISECONDS         12 // Of each frame of the UI
#define RZX_AUTOSAVE_SECONDS          60
#define RZX_SEEK_FRAMES               5
#define REWIND_FIRST_MILLISECONDS     300 // Holding the key, after the first step
#define REWIND_STEP_MILLISECONDS      100
#define RZX_SEEK_FIRST_FRAME          2  // The picture of the first ones isn't whole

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
char Main_rzx_name[PATHS_SIZE] = "";
char Main_rzx_path[PATHS_SIZE] = "";
bool Main_rzx_seeking = false;
uint32_t Main_rzx_seek_target;
float Main_rzx_seek_progress;
bool Main_rzx_waiting_key = false;
bool Main_rewinding = false;
bool Main_rewind_held = false;
int Main_rewind_index;

static Platform_Thread* thread = NULL;
static Platform_Atomic thread_running; // Written by the window thread, read by the emulation thread
static bool reset_request = false;
static Snapshot_Z80* snapshot_ready = NULL;
static Rzx_Recording* rzx_ready = NULL;
static bool rewind_request = false;
static bool rewind_was_paused;
static bool debugger_stop_request = false;
static bool sound_waits_for_frame = false; // A step of the debugger
static bool rewind_keys_released; // The ones of the game that were pressed when it started going back
static int64_t rewind_step_tick;
static bool rzx_was_playing = false;
static bool rzx_was_recording = false;
static char rzx_record_path[PATHS_SIZE]; // The file of the recording that starts
static bool rzx_take_over_was_pending = false;
static char rzx_message[128]; // The notification keeps the pointer
static uint32_t rzx_seek_start;
static bool rzx_wait_shown;           // It says that it waits for a key: the dialog of the file name can still be open
static bool rzx_key_released;         // While it waits for a key: the one that accepted the file name can still be pressed
static bool rzx_record_same_file;
static bool rzx_autosave_due = false;    // Something has been recorded since the last one
static bool rzx_autosave_running = false;
static bool rzx_autosave_failed = false; // It has already been told
static int64_t rzx_autosave_tick;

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

static void set_rzx_name(const char* file_name)
{
    snprintf(Main_rzx_name, sizeof(Main_rzx_name), "%s", Paths_get_file_name(file_name));
    snprintf(Main_rzx_path, sizeof(Main_rzx_path), "%s", file_name);
}

// Tells when a playback starts and how it ended
static void notify_rzx_playback(void)
{
    const bool take_over_was_pending = rzx_take_over_was_pending;
    rzx_take_over_was_pending = Rzx_take_over_pending;

    if (Rzx_playing && take_over_was_pending && !Rzx_take_over_pending)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_RZX_NOT_STARTED UI_TEXT_DETAIL "The playback ended before.");
    }

    if (Rzx_playing == rzx_was_playing)
    {
        return;
    }
    rzx_was_playing = Rzx_playing;

    if (Rzx_reviewing)
    {
        return; // The one that was being recorded
    }

    if (Rzx_playing)
    {
        UI_window_rzx_manager_show();

        const uint32_t seconds = Rzx_frames_total / FRAMES_PER_SECOND;
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_PLAY " Playing the recording." UI_TEXT_DETAIL "Length %u:%02u.", seconds / 60, seconds % 60);
    }
    else if (Rzx_playback_end == RZX_PLAYBACK_TAKEN_OVER)
    {
        return; // notify_rzx_recording tells it
    }
    else if (take_over_was_pending)
    {
        snprintf(rzx_message, sizeof(rzx_message), MESSAGE_RZX_NOT_STARTED UI_TEXT_DETAIL "The playback ended before.");
    }
    else if (Rzx_playback_end == RZX_PLAYBACK_FINISHED)
    {
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_STOP " Playback finished.");
    }
    else if (Rzx_playback_end == RZX_PLAYBACK_DESYNC)
    {
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_WARNING " Playback stopped." UI_TEXT_DETAIL "The emulation lost sync at frame %u of %u.",
            Rzx_frames_played, Rzx_frames_total);
    }
    else
    {
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_STOP " Playback stopped.");
    }

    UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, rzx_message);
}
#pragma endregion

#pragma region RZX playback
static void update_rzx_seek(void)
{
    if (Main_rzx_seeking && (!Rzx_playing || !Main_paused))
    {
        Main_rzx_seeking = false;
    }

    if (!Main_rzx_seeking)
    {
        return;
    }

    const int64_t end_tick = Platform_get_ticks() + PLATFORM_TICKS_PER_MILLISECOND * RZX_SEEK_MILLISECONDS;
    bool there;
    do
    {
        there = Spectrum_seek_rzx(Main_rzx_seek_target, RZX_SEEK_FRAMES);
    } while (!there && Platform_get_ticks() < end_tick);

    Main_rzx_seeking = !there;

    // Going back starts before the first position
    rzx_seek_start = min(rzx_seek_start, Rzx_frames_played);
    if (Main_rzx_seek_target > rzx_seek_start)
    {
        Main_rzx_seek_progress = (float)(Rzx_frames_played - rzx_seek_start) / (float)(Main_rzx_seek_target - rzx_seek_start);
    }
}

// The recording stays open and paused at its end. Going on from there plays it again
static void update_rzx_end(void)
{
    if (Rzx_playback_at_end)
    {
        Main_set_paused(true);
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, UI_TEXT_ICON_STOP " Playback finished.");
    }
}

void Main_seek_rzx(uint32_t frame)
{
    if ((Rzx_recording && !Rzx_record_review()) || !Rzx_playing || Rzx_take_over_pending)
    {
        return;
    }

    Main_set_paused(true);
    const uint32_t target = max(min(frame, Rzx_frames_total - 1), min(RZX_SEEK_FIRST_FRAME, Rzx_frames_total - 1));
    if (Main_rzx_seeking && target == Main_rzx_seek_target)
    {
        return;
    }

    Main_rzx_seeking = true;
    Main_rzx_seek_target = target;
    Main_rzx_seek_progress = 0.0f;
    rzx_seek_start = Rzx_frames_played;
}

void Main_go_to_rzx_bookmark(int index)
{
    if ((Rzx_recording && !Rzx_record_review()) || index >= Rzx_bookmark_count())
    {
        return;
    }

    Main_seek_rzx(Rzx_get_bookmark(index).frame + RZX_SEEK_FIRST_FRAME);
}

// It stays where it is, a few frames later to draw them
void Main_cancel_rzx_seek(void)
{
    if (Main_rzx_seeking)
    {
        Main_rzx_seek_target = min(Rzx_frames_played + RZX_SEEK_FIRST_FRAME, Rzx_frames_total - 1);
    }
}
#pragma endregion

#pragma region RZX recording
// Tells how a recording was written. If it failed, asks for another name: the recording is still in memory
static void notify_rzx_written(void)
{
    if (Rzx_record_unsaved || Rzx_record_write_result == RZX_ERR_WRITE || Rzx_record_write_result == RZX_ERR_NO_MEMORY)
    {
        rzx_autosave_due = false; // It would fail again
        UI_window_confirm_show("Recording not saved",
            Rzx_record_write_result == RZX_ERR_NO_MEMORY ?
                UI_TEXT_ICON_WARNING " There is not enough memory to write the file.\n      The recording is kept for now. Do you want to try again?" :
                UI_TEXT_ICON_WARNING " The file could not be written.\n      The recording is kept for now. Do you want to save it with another name?",
            "Save as", "Not now", UI_action_save_rzx);
        return;
    }

    const char* reason = NULL; // Why the core stopped it
    switch (Rzx_record_stop_reason)
    {
        case RZX_OK:                    break;
        case RZX_ERR_NO_MEMORY:         reason = "Not enough memory to go on."; break;
        case RZX_ERR_UNSUPPORTED_MODEL: reason = UI_action_recording_end_reason(Model_current); break;
        default:                        reason = "The state of the machine could not be read."; break;
    }

    const bool saved = Rzx_record_write_result == RZX_OK;
    if (reason != NULL)
    {
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_WARNING " %s" UI_TEXT_DETAIL "%s", saved ? "Recording stopped and saved." : "Recording stopped.", reason);
    }
    else if (saved)
    {
        const uint32_t seconds = Rzx_frames_recorded / FRAMES_PER_SECOND;
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_STOP " Recording saved." UI_TEXT_DETAIL "Length %u:%02u.", seconds / 60, seconds % 60);
    }
    else
    {
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_WARNING " Recording not saved." UI_TEXT_DETAIL "Nothing was recorded.");
    }

    UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, rzx_message);
}

// Tells when a recording starts and how it ended
static void notify_rzx_recording(void)
{
    if (Rzx_record_ended)
    {
        Rzx_record_ended = false;
        notify_rzx_written();
    }

    if (Rzx_recording != rzx_was_recording && Rzx_recording)
    {
        set_rzx_name(rzx_record_path);
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_RECORDING, NULL);
    }
    rzx_was_recording = Rzx_recording;
}

static void start_rzx_recording(void)
{
    // At the end there's nothing left to play: it goes on from a little before
    if (Rzx_playing && Rzx_frames_played + RZX_END_FRAMES > Rzx_frames_total)
    {
        while (!Spectrum_seek_rzx(Rzx_frames_total - min(Rzx_frames_total, RZX_END_FRAMES), RZX_SEEK_FRAMES))
        {
        }
    }

    const Rzx_Result result = Rzx_record_start(rzx_record_same_file ? NULL : rzx_record_path);
    if (result != RZX_OK)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, result == RZX_ERR_UNSUPPORTED_MODEL ?
            (Model_is_custom(Model_current) ? MESSAGE_RZX_NOT_STARTED UI_TEXT_DETAIL UI_RECORDING_ENDS_CUSTOM :
                Model_current->id == MODEL_INVES_SPECTRUM_PLUS_ID ? MESSAGE_RZX_NOT_STARTED UI_TEXT_DETAIL UI_RECORDING_ENDS_INVES : MESSAGE_RZX_NOT_STARTED UI_TEXT_DETAIL UI_RECORDING_ENDS_DIVMMC) :
            MESSAGE_RZX_NOT_STARTED UI_TEXT_DETAIL "Not enough memory.");
        return;
    }

    // The name is shown when it starts: taking over a playback can wait
    rzx_take_over_was_pending = Rzx_take_over_pending;
    rzx_autosave_failed = false;
}

static void rzx_save_work(void* data)
{
    Rzx_save_write(data);
}

static void rzx_autosave_done(void* data, bool completed)
{
    rzx_autosave_running = false;
    if (Rzx_save_end(data, NULL) != RZX_OK && completed && !rzx_autosave_failed)
    {
        rzx_autosave_failed = true;
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, UI_TEXT_ICON_WARNING " Recording not saved yet." UI_TEXT_DETAIL "The file could not be written.");
    }
}

// Writes the recording in progress each minute and when it's going to be reviewed, in case BadZX doesn't end well
static void update_rzx_autosave(bool paused)
{
    const int64_t tick = Platform_get_ticks();
    if (Rzx_recording && !rzx_autosave_due && !paused)
    {
        rzx_autosave_due = true;
        rzx_autosave_tick = tick;
    }

    if (!rzx_autosave_due || rzx_autosave_running || Main_rzx_seeking || (Rzx_recording && tick - rzx_autosave_tick < (int64_t)PLATFORM_TICKS_PER_SECOND * RZX_AUTOSAVE_SECONDS))
    {
        return;
    }

    rzx_autosave_due = false;
    Rzx_Save* save = Rzx_autosave_prepare();
    if (save != NULL)
    {
        rzx_autosave_running = true;
        Jobs_run_save(rzx_save_work, rzx_autosave_done, save);
    }
}

static bool is_player_pressing(void)
{
    return Keyboard_key_pressed || Joystick_kempston_data != 0x00 || Joystick_fuller_data != 0xff;
}

// Resuming also starts it, and going to another point cancels it
static void update_rzx_key_wait(void)
{
    if (!Main_rzx_waiting_key)
    {
        return;
    }

    if (!Rzx_playing || Main_rzx_seeking)
    {
        Main_rzx_waiting_key = false;
        return;
    }

    if (!rzx_wait_shown && !UI_modal_count)
    {
        rzx_wait_shown = true;
        UI_window_rzx_manager_show();
    }

    const bool pressing = is_player_pressing();
    rzx_key_released |= !pressing;
    if (!Main_paused || (rzx_key_released && pressing))
    {
        Main_rzx_waiting_key = false;
        Main_set_paused(false);
        start_rzx_recording();
    }
}

void Main_record_rzx(const char* file_name)
{
    rzx_record_same_file = file_name == NULL;
    if (file_name != NULL)
    {
        snprintf(rzx_record_path, sizeof(rzx_record_path), "%s", file_name);
    }

    // Paused to choose the point: it waits until the player is ready
    if (Rzx_playing && Main_paused)
    {
        Main_rzx_waiting_key = true;
        rzx_key_released = false;
        rzx_wait_shown = false;
        return;
    }

    start_rzx_recording();
}

void Main_stop_rzx(void)
{
    Main_rzx_waiting_key = false;

    if (Rzx_recording && Rzx_record_review())
    {
        Main_set_paused(true);
    }

    if (Rzx_reviewing && Rzx_review_modified)
    {
        // It was about to go on recording from here: it stays paused, as if it had started
        if (Rzx_take_over_pending)
        {
            Rzx_cancel_take_over();
            rzx_take_over_was_pending = false;
            Main_set_paused(true);
        }

        (void)Rzx_review_save();
        return;
    }

    // The player goes on from here
    if (Rzx_playing)
    {
        Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
        Main_set_paused(false);
        return;
    }

    (void)Rzx_record_stop();
}

void Main_undo_rzx_cut(void)
{
    if (Rzx_undo_cut())
    {
        Main_rzx_seeking = false;
        Main_seek_rzx(Rzx_cut_frame);
        rzx_autosave_due = true;
    }
}
#pragma endregion

#pragma region Rewind
static void show_rewind(int index)
{
    Main_rewind_index = index;
    Spectrum_show_rewind(index);
    Keyboard_update(); // It was drawn without the keys
}

static void end_rewind(void)
{
    Main_rewinding = false;
    Main_rewind_held = false;
    Rewind_forget_present();
}

static void start_rewind(void)
{
    // There is no rewind with an RZX: its manager has all to go back
    if (Rzx_playing || Rzx_recording)
    {
        Main_set_paused(true);
        UI_window_rzx_manager_show();
        return;
    }

    if (Rewind_count() == 0)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_NOT_REWOUND UI_TEXT_DETAIL "There is nothing to go back to yet.");
        return;
    }

    if (!Rewind_save_present())
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, Tape_saver_is_saving ? MESSAGE_NOT_REWOUND UI_TEXT_DETAIL "The Spectrum is saving to the tape." : MESSAGE_NOT_REWOUND UI_TEXT_DETAIL "Not enough memory.");
        return;
    }

    rewind_was_paused = Main_paused;
    Main_set_paused(true);
    Main_rewinding = true;
    rewind_keys_released = false;

    // The first step has to be noticed: it skips a state that has just been saved
    Main_rewind_index = Rewind_count();
    if (Main_rewind_index > 1 && Rewind_frame_number - Rewind_get_frame_number(Main_rewind_index - 1) < REWIND_STATE_FRAMES / 2)
    {
        Main_rewind_index--;
    }
}

// Holding the key goes back. Then it waits, paused, until the player goes on from there with a key of the game
static void update_rewind(void)
{
    const int64_t tick = Platform_get_ticks();

    // Not in the action: the menu that it closes had paused the emulation
    if (rewind_request)
    {
        rewind_request = false;
        if (!Main_rewinding)
        {
            start_rewind();
        }
        Main_rewind_to(Main_rewind_index - 1);
        rewind_step_tick = tick + PLATFORM_TICKS_PER_MILLISECOND * REWIND_FIRST_MILLISECONDS;
    }

    if (!Main_rewinding)
    {
        return;
    }

    // The pause button, a reset or something that was loaded
    if (!Main_paused)
    {
        end_rewind();
        return;
    }

    // The states are of what was there before: another disk, for example
    if (!Rewind_has_present() || Rzx_playing || Rzx_recording)
    {
        end_rewind();
        Main_set_paused(rewind_was_paused);
        return;
    }

    Main_rewind_held = !UI_modal_count && UI_is_shortcut_held(SHORTCUTS_ACTION_REWIND);
    if (Main_rewind_held)
    {
        rewind_keys_released = false;
        if (tick >= rewind_step_tick)
        {
            Main_rewind_to(Main_rewind_index - 1);
            rewind_step_tick = tick + PLATFORM_TICKS_PER_MILLISECOND * REWIND_STEP_MILLISECONDS;
        }
        return;
    }

    const bool pressing = is_player_pressing();
    rewind_keys_released |= !pressing;
    if (rewind_keys_released && pressing)
    {
        end_rewind();
        Main_set_paused(false);
    }
}

void Main_rewind(void)
{
    rewind_request = true;
}

void Main_rewind_to(int index)
{
    const int target = min(max(index, 0), Rewind_count());
    if (Main_rewinding && target != Main_rewind_index)
    {
        show_rewind(target);
    }
}

void Main_cancel_rewind(void)
{
    if (!Main_rewinding)
    {
        return;
    }

    Main_rewind_to(Rewind_count());
    end_rewind();
    Main_set_paused(rewind_was_paused);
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
        set_rzx_name(job->file_name);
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
        Main_rzx_waiting_key = false; // It was for the one before
        Rzx_playback_start(rzx_ready);
        rzx_ready = NULL;
        Main_run_new_machine();

        if (Rzx_playing)
        {
            rzx_was_playing = false; // It's announced also when another one was playing
        }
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

    *frame_in_progress = !Spectrum_emulate_frame();
    if (!*frame_in_progress)
    {
        if (sound_waits_for_frame)
        {
            sound_waits_for_frame = false;
            Audio_set_paused(false);
        }
        Rewind_frame();
        update_rzx_end();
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
    notify_rzx_playback();
    notify_rzx_recording(); // After it, as closing a recording can also write it
    update_rzx_autosave(paused);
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

        update_rewind();
        update_rzx_seek();
        update_rzx_key_wait();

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
static void rzx_finish_done(void* data, bool completed)
{
    size_t length;
    const Rzx_Result result = Rzx_save_end(data, &length);
    if (!completed)
    {
        return;
    }

    if (result == RZX_OK)
    {
        snprintf(rzx_message, sizeof(rzx_message), UI_TEXT_ICON_SAVE " Small copy saved." UI_TEXT_DETAIL "%u KB.", (unsigned)((length + 1023) / 1024));
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, rzx_message);
        return;
    }

    UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, result == RZX_ERR_NO_MEMORY ? MESSAGE_RZX_NOT_FINISHED UI_TEXT_DETAIL "Not enough memory." :
        result == RZX_ERR_TOO_BIG ? MESSAGE_RZX_NOT_FINISHED UI_TEXT_DETAIL "The recording is too long." :
        MESSAGE_RZX_NOT_FINISHED UI_TEXT_DETAIL "The file could not be written.");
    UI_action_save_failed();
}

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

void Main_save_rzx(const char* file_name)
{
    // An unsaved recording can be saved while another one plays, which keeps its name
    const bool other_plays = Rzx_record_unsaved && Rzx_playing;
    if (Rzx_record_save(file_name) == RZX_OK && !other_plays)
    {
        set_rzx_name(file_name);
    }

    notify_rzx_written();
}

void Main_finish_rzx(const char* file_name)
{
    if (!Rzx_playing)
    {
        // It ended while the name was typed
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_RZX_NOT_FINISHED UI_TEXT_DETAIL "The playback ended before.");
        return;
    }

    Rzx_Save* save = Rzx_finish_prepare(file_name);
    if (save == NULL)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_RZX_NOT_FINISHED UI_TEXT_DETAIL "Not enough memory.");
        return;
    }

    Jobs_run_save(rzx_save_work, rzx_finish_done, save);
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
