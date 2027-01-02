#include "main_internal.h"

#include <stdio.h>
#include "compiler.h"
#include "main.h"
#include "spectrum.h"
#include "keyboard.h"
#include "joystick.h"
#include "game_controller.h"
#include "models.h"
#include "tape_saver.h"
#include "rewind.h"
#include "jobs.h"
#include "paths.h"
#include "platform.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_actions.h"
#include "ui_window_confirm.h"
#include "ui_window_notification.h"
#include "ui_window_rzx_manager.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_RZX_NOT_FINISHED      UI_TEXT_ICON_WARNING " Small copy not saved."
#define MESSAGE_RZX_NOT_STARTED       UI_TEXT_ICON_WARNING " Recording not started."
#define MESSAGE_NOT_REWOUND           UI_TEXT_ICON_REWIND " Can't rewind now."

#define FRAMES_PER_SECOND             50
#define RZX_SEEK_MILLISECONDS         12  // Of each frame of the UI
#define RZX_AUTOSAVE_SECONDS          60
#define RZX_SEEK_FRAMES               5
#define RZX_SEEK_FIRST_FRAME          2   // The picture of the first ones isn't whole
#define REWIND_FIRST_MILLISECONDS     300 // Holding the key, after the first step
#define REWIND_STEP_MILLISECONDS      100

char Main_rzx_name[PATHS_SIZE] = "";
char Main_rzx_path[PATHS_SIZE] = "";
bool Main_rzx_seeking = false;
uint32_t Main_rzx_seek_target;
float Main_rzx_seek_progress;
bool Main_rzx_waiting_key = false;

bool Main_rewinding = false;
bool Main_rewind_held = false;
int Main_rewind_index;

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

static bool rewind_request = false;
static bool rewind_was_paused;
static bool rewind_keys_released; // The ones of the game that were pressed when it started going back
static int64_t rewind_step_tick;

static bool is_player_pressing(void)
{
    // A fire button that is held is still pressed while the autofire releases it
    for (int i = 0; i < JOYSTICK_COUNT; i++)
    {
        if (Game_controller_joystick_data[i].fire && Settings_current.devices.joysticks[i].type != JOYSTICK_TYPE_NONE)
        {
            return true;
        }
    }

    return Keyboard_key_pressed || Joystick_kempston_data != 0x00 || Joystick_fuller_data != 0xff;
}

#pragma region RZX playback
void Main_set_rzx_name(const char* file_name)
{
    snprintf(Main_rzx_name, sizeof(Main_rzx_name), "%s", Paths_get_file_name(file_name));
    snprintf(Main_rzx_path, sizeof(Main_rzx_path), "%s", file_name);
}

void Main_start_rzx_playback(Rzx_Recording* recording)
{
    Main_rzx_waiting_key = false; // It was for the one before
    Rzx_playback_start(recording);
    Main_run_new_machine();

    if (Rzx_playing)
    {
        rzx_was_playing = false; // It's announced also when another one was playing
    }
}

// Tells when a playback starts and how it ended
void Main_notify_rzx_playback(void)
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
        return; // Main_notify_rzx_recording tells it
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

void Main_update_rzx_seek(void)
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
void Main_update_rzx_end(void)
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

// Tells when a recording starts and how it ended
void Main_notify_rzx_recording(void)
{
    if (Rzx_record_ended)
    {
        Rzx_record_ended = false;
        notify_rzx_written();
    }

    if (Rzx_recording != rzx_was_recording && Rzx_recording)
    {
        Main_set_rzx_name(rzx_record_path);
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_RECORDING, NULL);
    }
    rzx_was_recording = Rzx_recording;
}

// Writes the recording in progress each minute and when it's going to be reviewed, in case BadZX doesn't end well
void Main_update_rzx_autosave(bool paused)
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

// Resuming also starts it, and going to another point cancels it
void Main_update_rzx_key_wait(void)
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

void Main_save_rzx(const char* file_name)
{
    // An unsaved recording can be saved while another one plays, which keeps its name
    const bool other_plays = Rzx_record_unsaved && Rzx_playing;
    if (Rzx_record_save(file_name) == RZX_OK && !other_plays)
    {
        Main_set_rzx_name(file_name);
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
void Main_update_rewind(void)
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
