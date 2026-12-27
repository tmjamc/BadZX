#include "measure.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"
#include "win_app.h"
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define NOTES_SIZE          8192
#define NOTE_SIZE           256
#define LIMIT_COUNT         14
#define FIRST_VALUES_COUNT  60
#define WARM_UP_SECONDS     2  // Not measured, after each change

typedef struct
{
    int count;
    double sum;
    double min;
    double max;
    int ranges[LIMIT_COUNT + 1];
    float first_values[FIRST_VALUES_COUNT]; // They show if there is a pattern
} Series;

// The ways of showing the frames are measured apart
typedef struct
{
    Series requests;
    Series starts;
    Series shown;
    Series work;
    Series show;
    int repeated_requests;
    int short_requests;
} Mode;

// In milliseconds
static const double LIMITS[LIMIT_COUNT] = { 1.0, 2.0, 5.0, 10.0, 15.0, 18.0, 19.0, 19.5, 20.5, 21.0, 22.0, 25.0, 30.0, 40.0 };

static const char* const MODE_NAMES[] =
{
    "Window, at the pace of the sound",
    "Window, at the pace of the monitor",
    "Full screen, at the pace of the sound",
    "Full screen, at the pace of the monitor"
};

#define MODE_COUNT          4

static bool enabled = false;
static Platform_Lock lock = PLATFORM_LOCK_INIT; // For all the variables below
static int64_t first_tick;
static int64_t close_tick = 0; // 0 if it doesn't close by itself
static int64_t measure_from_tick;
static Mode modes[MODE_COUNT];
static int current_mode = -1;

// 0 if there isn't a previous one to measure from
static int64_t last_request_tick = 0;
static int64_t last_start_tick = 0;
static int64_t last_shown_tick = 0;
static bool sound_made = false; // Since the last request

static char notes[NOTES_SIZE];
static size_t notes_length = 0;
static char last_note[NOTE_SIZE];

static void add_value(Series* series, int64_t ticks)
{
    const double value = (double)ticks / PLATFORM_TICKS_PER_MILLISECOND;

    if (series->count == 0 || value < series->min)
    {
        series->min = value;
    }

    if (series->count == 0 || value > series->max)
    {
        series->max = value;
    }

    if (series->count < FIRST_VALUES_COUNT)
    {
        series->first_values[series->count] = (float)value;
    }

    int range = 0;
    while (range < LIMIT_COUNT && value >= LIMITS[range])
    {
        range++;
    }

    series->ranges[range]++;
    series->sum += value;
    series->count++;
}

// The time since the last one
static void add_interval(Series* series, int64_t* last_tick, int64_t tick)
{
    if (*last_tick != 0)
    {
        add_value(series, tick - *last_tick);
    }

    *last_tick = tick;
}

static void warm_up(int64_t tick)
{
    measure_from_tick = tick + (int64_t)WARM_UP_SECONDS * PLATFORM_TICKS_PER_SECOND;
    last_request_tick = 0;
    last_start_tick = 0;
    last_shown_tick = 0;
}

static void print_series(const char* name, const Series* series, bool with_first_values)
{
    if (series->count == 0)
    {
        printf("  %s: nothing measured\n", name);
        return;
    }

    printf("  %s: %d, mean %.3f ms, min %.2f, max %.2f\n", name, series->count, series->sum / series->count, series->min, series->max);

    printf("   ");
    for (int i = 0; i <= LIMIT_COUNT; i++)
    {
        if (series->ranges[i] == 0)
        {
            continue;
        }

        if (i == LIMIT_COUNT)
        {
            printf(" [%g or more: %d]", LIMITS[i - 1], series->ranges[i]);
        }
        else
        {
            printf(" [%g-%g: %d]", i == 0 ? 0.0 : LIMITS[i - 1], LIMITS[i], series->ranges[i]);
        }
    }
    printf("\n");

    if (with_first_values)
    {
        printf("    First ones:");
        for (int i = 0; i < min(series->count, FIRST_VALUES_COUNT); i++)
        {
            printf(" %.1f", series->first_values[i]);
        }
        printf("\n");
    }
}

static const char* get_variable(const char* name)
{
    const char* value = getenv(name);
    return value != NULL ? value : "-";
}

void Measure_start(int seconds)
{
    enabled = true;
    first_tick = Platform_get_ticks();
    close_tick = seconds > 0 ? first_tick + seconds * PLATFORM_TICKS_PER_SECOND : 0;
    Platform_attach_console();
    Measure_note("Session: %s, desktop: %s", get_variable("XDG_SESSION_TYPE"), get_variable("XDG_CURRENT_DESKTOP"));
}

void Measure_end(void)
{
    if (!enabled)
    {
        return;
    }

    enabled = false;
    printf("\nBadZX measurements\n%s", notes);

    for (int i = 0; i < MODE_COUNT; i++)
    {
        const Mode* mode = &modes[i];
        if (mode->shown.count == 0)
        {
            continue;
        }

        printf("\n%s\n", MODE_NAMES[i]);
        print_series("Time between requests of sound", &mode->requests, true);
        printf("    Requests that repeated the last sound: %d, without enough sound in the queue: %d\n", mode->repeated_requests, mode->short_requests);
        print_series("Time between starts of frames", &mode->starts, false);
        print_series("Time between frames shown", &mode->shown, true);
        print_series("Time to make a frame", &mode->work, false);
        print_series("Time to show a frame", &mode->show, false);
    }

    fflush(stdout);
}

void Measure_note(const char* format, ...)
{
    if (!enabled)
    {
        return;
    }

    char note[NOTE_SIZE];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(note, sizeof(note), format, arguments);
    va_end(arguments);

    Platform_lock(&lock);
    if (strcmp(note, last_note) != 0)
    {
        const double seconds = (double)(Platform_get_ticks() - first_tick) / PLATFORM_TICKS_PER_SECOND;
        const int length = snprintf(&notes[notes_length], NOTES_SIZE - notes_length, "%6.1f s  %s\n", seconds, note);
        notes_length = min(notes_length + (size_t)length, NOTES_SIZE - 1);
        memcpy(last_note, note, sizeof(last_note));
    }
    Platform_unlock(&lock);
}

void Measure_sound_request(bool direct, int missing_samples)
{
    if (!enabled)
    {
        return;
    }

    const int64_t tick = Platform_get_ticks();

    Platform_lock(&lock);
    if (current_mode >= 0 && tick >= measure_from_tick)
    {
        Mode* mode = &modes[current_mode];
        add_interval(&mode->requests, &last_request_tick, tick);

        if (direct && !sound_made)
        {
            mode->repeated_requests++;
        }

        if (missing_samples > 0)
        {
            mode->short_requests++;
        }
    }
    sound_made = false;
    Platform_unlock(&lock);
}

void Measure_sound_made(void)
{
    if (!enabled)
    {
        return;
    }

    Platform_lock(&lock);
    sound_made = true;
    Platform_unlock(&lock);
}

void Measure_frame(bool full_screen, bool synchronized, int64_t start_tick, int64_t ready_tick)
{
    if (!enabled)
    {
        return;
    }

    const int64_t shown_tick = Platform_get_ticks();
    const int new_mode = (full_screen ? 2 : 0) + (synchronized ? 1 : 0);

    Platform_lock(&lock);
    if (new_mode != current_mode)
    {
        current_mode = new_mode;
        warm_up(shown_tick);
    }

    if (close_tick != 0 && shown_tick >= close_tick)
    {
        close_tick = 0;
        WinApp_close();
    }

    if (start_tick >= measure_from_tick)
    {
        Mode* mode = &modes[current_mode];
        add_interval(&mode->starts, &last_start_tick, start_tick);
        add_interval(&mode->shown, &last_shown_tick, shown_tick);
        add_value(&mode->work, ready_tick - start_tick);
        add_value(&mode->show, shown_tick - ready_tick);
    }
    Platform_unlock(&lock);
}

void Measure_skip(void)
{
    if (!enabled)
    {
        return;
    }

    Platform_lock(&lock);
    warm_up(Platform_get_ticks());
    Platform_unlock(&lock);
}
