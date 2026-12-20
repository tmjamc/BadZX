#include "main.h"

#include <stdint.h>
#include <windows.h>
#include "spectrum.h"
#include "wd_1793.h"
#include "display.h"
#include "audio.h"
#include "win_app.h"
#include "snapshot.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "ui_window_notification.h"
#include "ui_window_sound_manager.h"
#include "glad/gl.h"
#include "str.h"
#include "jobs.h"
#include "settings.h"
#include "tape_player.h"
#include "u_pd_765_a.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define FRAME_DURATION_MILLISECONDS   20
#define FRAME_START_SPIN_MILLISECONDS 18

typedef struct
{
    char* file_name;
    Snapshot_Z80* snapshot;
    Snapshot_Z80Result result;
} SnapshotJob;

bool Main_paused = false;
float Main_frame_time = 0.0f;
volatile long Main_frame_audio_sync_active = true;

static HANDLE thread_handle = NULL;
static bool thread_running = false;
static bool reset_request = false;
static Snapshot_Z80* snapshot_ready = NULL;
static int64_t ticks_per_millisecond;

static bool show_error_message(const char* message)
{
    MessageBoxA(NULL, message, NULL, MB_OK | MB_ICONERROR);
    return false;
}

static inline int64_t get_tick(void)
{
    LARGE_INTEGER tick;
    QueryPerformanceCounter(&tick);
    return tick.QuadPart;
}

static void snapshot_load_work(void* data)
{
    SnapshotJob* job = data;
    Snapshot_Z80Result result;
    job->snapshot = Snapshot_z80_read_from_file(job->file_name, &result);
}

static void snapshot_load_done(void* data, bool completed)
{
    SnapshotJob* job = data;

    if (completed && job->snapshot != NULL)
    {
        Snapshot_z80_free(snapshot_ready);
        snapshot_ready = job->snapshot;
    }
    else
    {
        Snapshot_z80_free(job->snapshot);
    }

    free(job->file_name);
    free(job);
}

static void snapshot_save_work(void* data)
{
    SnapshotJob* job = data;
    job->result = Snapshot_z80_write(job->snapshot, job->file_name);
}

static void snapshot_save_done(void* data, bool completed)
{
    (void)completed;

    SnapshotJob* job = data;
    Snapshot_z80_free(job->snapshot);
    free(job->file_name);
    free(job);
}

static SnapshotJob* new_snapshot_job(const char* file_name)
{
    SnapshotJob* job = calloc(1, sizeof(SnapshotJob));
    if (job == NULL)
    {
        return NULL;
    }

    job->file_name = string_copy(file_name);
    if (job->file_name == NULL)
    {
        free(job);
        return NULL;
    }

    return job;
}

static inline void process_requests(void)
{
    if (snapshot_ready != NULL)
    {
        Snapshot_z80_apply(snapshot_ready);
        Snapshot_z80_free(snapshot_ready);
        snapshot_ready = NULL;
        Main_set_paused(false);
    }

    if (reset_request)
    {
        Spectrum_reset();
        Main_set_paused(false);
        reset_request = false;
    }
}

static inline void render_frame(void)
{
    Display_set_main_gl_context();
    Display_in_thread_render();

    if (Settings_current.windows.ui_detached)
    {
        const float* color = UI_theme_current->UI_BACKGROUND_COLOR;

        glFlush();
        Display_set_ui_gl_context();
        glViewport(0, 0, (int)UI_viewport_width, (int)UI_viewport_height);
        glClearColor(color[0], color[1], color[2], color[3]);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    else
    {
        UI_set_viewport((int)Display_viewport_width, (int)Display_viewport_height);
    }

    UI_render();

    glFlush();
}

static inline void wait(HANDLE timer)
{
    // Wait 100 ns (theoretically, in practice it's usually between 0.5 and 1 ms)
    LARGE_INTEGER due_time = { .QuadPart = -1 };
    SetWaitableTimer(timer, &due_time, 0, NULL, NULL, FALSE);
    WaitForSingleObject(timer, INFINITE);
}

static inline void wait_for_next_frame(HANDLE timer, int64_t frame_start_tick)
{
    while (thread_running)
    {
        if (_InterlockedCompareExchange(&Main_frame_audio_sync_active, 0, 0) == true)
        {
            if (_InterlockedCompareExchange(&Audio_changed, 0, 0) == true)
            {
                _InterlockedExchange(&Audio_changed, false);
                UI_window_sound_manager_update_devices();
                break;
            }

            if (Audio_take_next_frame_request())
            {
                float test = (float)(get_tick() - frame_start_tick) / (float)ticks_per_millisecond;
                if (test > 30.0f)
                {
                    printf("%f", test);
                }
                break;
            }

            if (get_tick() < frame_start_tick + ticks_per_millisecond * FRAME_START_SPIN_MILLISECONDS)
            {
                wait(timer);
            }
            else
            {
                // Spinlock
                YieldProcessor();
            }
        }
        else
        {
            if (get_tick() >= frame_start_tick + ticks_per_millisecond * FRAME_DURATION_MILLISECONDS)
            {
                break;
            }

            wait(timer);
        }
    }
}

static DWORD WINAPI thread_run(void* param)
{
    (void)param;

    LARGE_INTEGER ticks_per_second;
    QueryPerformanceFrequency(&ticks_per_second);
    ticks_per_millisecond = ticks_per_second.QuadPart / 1000;

    HANDLE timer = CreateWaitableTimerEx(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);

    Display_in_thread_init();
    UI_init();

    thread_running = true;
    while (thread_running)
    {
        const int64_t frame_start_tick = get_tick();

        // Spectrum_set_throttle(UI_key_pressed[VK_F1]);
        Spectrum_set_throttle(UI_key_pressed[VK_F1] || (Settings_current.devices.tape_fast_loading && (Tape_player_loader_active || Tape_player_is_loading)));

        process_requests();

        if (!Main_paused)
        {
            Spectrum_emulate_frame();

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
        }
        
        render_frame();

        Main_frame_time = (float)(get_tick() - frame_start_tick) / (float)ticks_per_millisecond;

        if (!Main_paused && Spectrum_update_throttling())
        {
            continue;
        }

        wait_for_next_frame(timer, frame_start_tick);
    }

    UI_clean_up();
    Display_in_thread_clean_up();

    CloseHandle(timer);

    return 0ul;
}

bool Main_init(void)
{
    if (!Display_init() || !Audio_init())
    {
        return false;
    }

    Spectrum_init();

    return true;
}

void Main_clean_up(void)
{
    Spectrum_clean_up();
    
    Audio_clean_up();
    Display_clean_up();
}

void Main_reset(void)
{
    reset_request = true;
}

void Main_load_snapshot(const char* file_name)
{
    SnapshotJob* job = new_snapshot_job(file_name);
    if (job == NULL)
    {
        return;
    }

    Jobs_run(snapshot_load_work, snapshot_load_done, job);
}

void Main_save_snapshot(const char* file_name)
{
    SnapshotJob* job = new_snapshot_job(file_name);
    if (job == NULL)
    {
        return;
    }

    job->snapshot = Snapshot_z80_capture();
    if (job->snapshot == NULL)
    {
        free(job->file_name);
        free(job);
        return;
    }

    Jobs_run(snapshot_save_work, snapshot_save_done, job);
}

bool Main_start(void)
{
    if (!SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS))
    {
        return show_error_message("Error setting priority class");
    }

    thread_handle = CreateThread(NULL, 0, thread_run, NULL, 0, NULL);
    if (thread_handle == NULL)
    {
        return show_error_message("Error starting render thread");
    }

    return true;
}

void Main_stop(void)
{
    thread_running = false;

    WaitForSingleObject(thread_handle, INFINITE);
    CloseHandle(thread_handle);
}

void Main_set_paused(bool paused)
{
    Main_paused = paused;
    Audio_set_muted(paused);
}
