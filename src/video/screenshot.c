#include "screenshot.h"

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "miniz.h"
#include "display.h"
#include "file.h"
#include "ula.h"
#include "jobs.h"
#include "paths.h"
#include "platform.h"
#include "str.h"
#include "ui_text.h"
#include "ui_main.h"
#include "ui_actions.h"
#include "ui_window_notification.h"
#include "ui_window_screenshot.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define CHANNELS          3
#define COMPRESSION_LEVEL 6
#define SAME_SECOND_MAX   100

#define MESSAGE_NOT_SAVED UI_TEXT_ICON_WARNING " %s not saved."

typedef struct
{
    uint8_t* pixels; // From the bottom row to the top one
    int width;
    int height;
    int channels;
    const char* what;
    uint32_t version;
    uint32_t* saved_version; // NULL if nobody needs to know it
    char name[64];
    char* path;
    File_WriteResult result;
    bool no_memory;
    bool in_user_folder;
} ScreenshotJob;

int Screenshot_shown_width = 0;
int Screenshot_shown_height = 0;
bool Screenshot_has_gigascreen = false;

static bool requested = false;
static uint8_t* shown_pixels = NULL;   // As the ones of ScreenshotJob
static uint32_t* raw_frame = NULL;     // The mix of GigaScreen, as the shaders do it
static uint32_t* unmixed_frame = NULL; // A copy of Display_frame
static char message[512]; // The notification keeps the pointer

static void free_job(ScreenshotJob* job)
{
    free(job->pixels);
    free(job->path);
    free(job);
}

// In the folder of the pictures, or in the one of the user if there is none. The second one of the same second gets a number
static char* make_path(const char* name, bool* in_user_folder)
{
    char* folder = Platform_get_user_folder(PLATFORM_USER_FOLDER_PICTURES);
    *in_user_folder = folder == NULL;
    if (folder == NULL)
    {
        folder = Platform_get_user_folder(PLATFORM_USER_FOLDER_HOME);
    }
    if (folder == NULL)
    {
        return NULL;
    }

    char* path = string_format("%s" PATHS_SEPARATOR_TEXT "BadZX" PATHS_SEPARATOR_TEXT "%s.png", folder, name);
    for (int i = 2; i < SAME_SECOND_MAX && path != NULL && Paths_file_exists(path); i++)
    {
        free(path);
        path = string_format("%s" PATHS_SEPARATOR_TEXT "BadZX" PATHS_SEPARATOR_TEXT "%s (%d).png", folder, name, i);
    }

    free(folder);
    return path;
}

static void save_work(void* data)
{
    ScreenshotJob* job = data;

    size_t length = 0;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(job->pixels, job->width, job->height, job->channels, &length, COMPRESSION_LEVEL, MZ_TRUE);
    job->path = make_path(job->name, &job->in_user_folder);
    job->no_memory = png == NULL || job->path == NULL;

    if (!job->no_memory)
    {
        Paths_create_folders(job->path);
        job->result = File_write(job->path, png, length);
    }

    mz_free(png);
}

static void save_done(void* data, bool completed)
{
    ScreenshotJob* job = data;

    if (completed)
    {
        if (job->no_memory)
        {
            snprintf(message, sizeof(message), MESSAGE_NOT_SAVED UI_TEXT_DETAIL "Not enough memory.", job->what);
        }
        else if (job->result != FILE_WRITE_OK)
        {
            snprintf(message, sizeof(message), MESSAGE_NOT_SAVED UI_TEXT_DETAIL "The file could not be written.", job->what);
        }
        else
        {
            snprintf(message, sizeof(message), UI_TEXT_ICON_DISPLAY " %s saved in your %s." UI_TEXT_DETAIL "%s", job->what, job->in_user_folder ? "home folder" : "pictures", Paths_get_file_name(job->path));
            if (job->saved_version != NULL)
            {
                *job->saved_version = job->version;
            }
        }
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, message);

        if (job->no_memory || job->result != FILE_WRITE_OK)
        {
            UI_action_save_failed();
        }
    }

    free_job(job);
}

static void mix_frames(uint32_t* result, const uint32_t* current, const uint32_t* previous, float previous_weight)
{
    uint8_t* out = (uint8_t*)result;
    const uint8_t* cur = (const uint8_t*)current;
    const uint8_t* prev = (const uint8_t*)previous;

    for (size_t i = 0; i < ULA_FRAME_SIZE * sizeof(uint32_t); i++)
    {
        out[i] = (uint8_t)(cur[i] * (1.0f - previous_weight) + prev[i] * previous_weight + 0.5f);
    }
}

void Screenshot_take(void)
{
    requested = true;
}

void Screenshot_frame(void)
{
    if (!requested)
    {
        return;
    }

    requested = false;

    // Another window can have opened since the key was pressed
    if (UI_modal_count)
    {
        return;
    }

    Screenshot_discard();

    raw_frame = malloc(ULA_FRAME_SIZE * sizeof(uint32_t));
    unmixed_frame = malloc(ULA_FRAME_SIZE * sizeof(uint32_t));
    shown_pixels = Display_read_screen(&Screenshot_shown_width, &Screenshot_shown_height);
    if (raw_frame == NULL || unmixed_frame == NULL || shown_pixels == NULL)
    {
        Screenshot_discard();
        return;
    }

    const float previous_weight = Display_get_previous_frame_weight();
    mix_frames(raw_frame, Display_frame, Display_previous_frame, previous_weight);
    memcpy(unmixed_frame, Display_frame, ULA_FRAME_SIZE * sizeof(uint32_t));
    Screenshot_has_gigascreen = previous_weight > 0.0f;
    UI_window_screenshot_open();
}

void Screenshot_get_raw_size(bool border, int* width, int* height)
{
    *width = border ? ULA_FRAME_WIDTH : ULA_FRAME_WIDTH - ULA_FRAME_BORDER * 2;
    *height = border ? ULA_FRAME_HEIGHT : ULA_FRAME_HEIGHT - ULA_FRAME_BORDER * 2;
}

static uint8_t* make_raw_pixels(const uint32_t* frame, bool border, int* width, int* height)
{
    Screenshot_get_raw_size(border, width, height);

    uint8_t* pixels = malloc((size_t)*width * (size_t)*height * CHANNELS);
    if (pixels == NULL)
    {
        return NULL;
    }

    const int margin = border ? 0 : ULA_FRAME_BORDER;
    uint8_t* out = pixels;
    for (int y = *height - 1; y >= 0; y--)
    {
        const uint32_t* row = frame + (margin + y) * ULA_FRAME_WIDTH + margin;
        for (int x = 0; x < *width; x++)
        {
            *out++ = (uint8_t)(row[x] >> 16);
            *out++ = (uint8_t)(row[x] >> 8);
            *out++ = (uint8_t)row[x];
        }
    }
    return pixels;
}

void Screenshot_save_picture(uint8_t* pixels, int width, int height, int channels, const char* title, const char* what, uint32_t version, uint32_t* saved_version)
{
    ScreenshotJob* job = calloc(1, sizeof(ScreenshotJob));
    if (job == NULL)
    {
        free(pixels);
        return;
    }

    job->pixels = pixels;
    job->width = width;
    job->height = height;
    job->channels = channels;
    job->what = what;
    job->version = version;
    job->saved_version = saved_version;

    // Without colons, which Windows doesn't allow in a name
    char date[32];
    const time_t now = time(NULL);
    const struct tm* local = localtime(&now);
    const bool has_date = local != NULL && strftime(date, sizeof(date), " %Y-%m-%d %H.%M.%S", local) != 0;
    snprintf(job->name, sizeof(job->name), "%s%s", title, has_date ? date : "");

    Jobs_run_save(save_work, save_done, job);
}

void Screenshot_save(bool raw, bool border, bool disable_gigascreen)
{
    if (raw_frame == NULL || unmixed_frame == NULL || shown_pixels == NULL)
    {
        return;
    }

    uint8_t* pixels = shown_pixels;
    int width = Screenshot_shown_width;
    int height = Screenshot_shown_height;

    if (raw)
    {
        pixels = make_raw_pixels(disable_gigascreen ? unmixed_frame : raw_frame, border, &width, &height);
        if (pixels == NULL)
        {
            return;
        }
    }
    else
    {
        shown_pixels = NULL;
    }

    Screenshot_save_picture(pixels, width, height, CHANNELS, "BadZX", "Screenshot", 0, NULL);
    Screenshot_discard();
}

void Screenshot_discard(void)
{
    free(shown_pixels);
    shown_pixels = NULL;
    free(raw_frame);
    raw_frame = NULL;
    free(unmixed_frame);
    unmixed_frame = NULL;
}
