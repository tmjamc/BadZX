#include "screenshot.h"

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "miniz.h"
#include "display.h"
#include "file.h"
#include "jobs.h"
#include "paths.h"
#include "platform.h"
#include "str.h"
#include "ui_text.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define CHANNELS          3
#define COMPRESSION_LEVEL 6
#define SAME_SECOND_MAX   100

#define MESSAGE_NOT_SAVED UI_TEXT_ICON_WARNING " Screenshot not saved."

typedef struct
{
    uint8_t* pixels; // From the bottom row to the top one
    int width;
    int height;
    char name[64];
    char* path;
    File_WriteResult result;
    bool no_memory;
    bool in_user_folder;
} ScreenshotJob;

static bool requested = false;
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
    void* png = tdefl_write_image_to_png_file_in_memory_ex(job->pixels, job->width, job->height, CHANNELS, &length, COMPRESSION_LEVEL, MZ_TRUE);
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
            snprintf(message, sizeof(message), MESSAGE_NOT_SAVED UI_TEXT_DETAIL "Not enough memory.");
        }
        else if (job->result != FILE_WRITE_OK)
        {
            snprintf(message, sizeof(message), MESSAGE_NOT_SAVED UI_TEXT_DETAIL "The file could not be written.");
        }
        else
        {
            snprintf(message, sizeof(message), UI_TEXT_ICON_DISPLAY " Screenshot saved in your %s." UI_TEXT_DETAIL "%s", job->in_user_folder ? "home folder" : "pictures", Paths_get_file_name(job->path));
        }
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, message);
    }

    free_job(job);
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

    ScreenshotJob* job = calloc(1, sizeof(ScreenshotJob));
    if (job == NULL)
    {
        return;
    }

    job->pixels = Display_read_screen(&job->width, &job->height);
    if (job->pixels == NULL)
    {
        free_job(job);
        return;
    }

    // Without colons, which Windows doesn't allow in a name
    const time_t now = time(NULL);
    const struct tm* local = localtime(&now);
    if (local == NULL || strftime(job->name, sizeof(job->name), "BadZX %Y-%m-%d %H.%M.%S", local) == 0)
    {
        snprintf(job->name, sizeof(job->name), "BadZX");
    }

    Jobs_run(save_work, save_done, job);
}
