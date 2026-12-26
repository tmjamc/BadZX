#include "platform.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "embedded_resources.h"
#include "str.h"

// Linux and macOS

#define NANOSECONDS_PER_SECOND 1000000000LL
#define NANOSECONDS_PER_TICK   (NANOSECONDS_PER_SECOND / PLATFORM_TICKS_PER_SECOND)
#define BRIEF_WAIT_NANOSECONDS 500000
#define FOLDER_PERMISSIONS     0755

#ifdef __APPLE__
#define SETTINGS_FOLDER "Library/Application Support"
#else
#define SETTINGS_FOLDER ".config"
#endif

struct Platform_Thread
{
    pthread_t handle;
    Platform_ThreadFunction function;
    void* data;
    pthread_mutex_t lock; // For the two fields below
    pthread_cond_t ended_condition;
    bool ended;
};

int64_t Platform_get_ticks(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * PLATFORM_TICKS_PER_SECOND + now.tv_nsec / NANOSECONDS_PER_TICK;
}

void Platform_wait_briefly(void)
{
    const struct timespec time = { .tv_nsec = BRIEF_WAIT_NANOSECONDS };
    nanosleep(&time, NULL);
}

void Platform_pause_cpu(void)
{
#if defined(__x86_64__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ volatile("yield");
#endif
}

static void* thread_run(void* param)
{
    Platform_Thread* thread = param;
    thread->function(thread->data);

    pthread_mutex_lock(&thread->lock);
    thread->ended = true;
    pthread_cond_signal(&thread->ended_condition);
    pthread_mutex_unlock(&thread->lock);
    return NULL;
}

static void free_thread(Platform_Thread* thread)
{
    pthread_cond_destroy(&thread->ended_condition);
    pthread_mutex_destroy(&thread->lock);
    free(thread);
}

Platform_Thread* Platform_thread_start(Platform_ThreadFunction function, void* data)
{
    Platform_Thread* thread = malloc(sizeof(Platform_Thread));
    if (thread == NULL)
    {
        return NULL;
    }

    thread->function = function;
    thread->data = data;
    thread->ended = false;
    pthread_mutex_init(&thread->lock, NULL);
    pthread_cond_init(&thread->ended_condition, NULL);

    if (pthread_create(&thread->handle, NULL, thread_run, thread) != 0)
    {
        free_thread(thread);
        return NULL;
    }

    return thread;
}

bool Platform_thread_wait(Platform_Thread* thread, int milliseconds)
{
    // The clock that pthread_cond_timedwait uses: macOS can't change it
    struct timespec limit;
    clock_gettime(CLOCK_REALTIME, &limit);
    const int64_t nanoseconds = limit.tv_nsec + milliseconds % 1000 * 1000000LL;
    limit.tv_sec += milliseconds / 1000 + nanoseconds / NANOSECONDS_PER_SECOND;
    limit.tv_nsec = nanoseconds % NANOSECONDS_PER_SECOND;

    pthread_mutex_lock(&thread->lock);
    int result = 0;
    while (!thread->ended && result != ETIMEDOUT)
    {
        result = pthread_cond_timedwait(&thread->ended_condition, &thread->lock, &limit);
    }
    const bool ended = thread->ended;
    pthread_mutex_unlock(&thread->lock);

    if (!ended)
    {
        // It still uses its structure
        pthread_detach(thread->handle);
        return false;
    }

    pthread_join(thread->handle, NULL);
    free_thread(thread);
    return true;
}

void Platform_thread_wait_from_window(Platform_Thread* thread)
{
    pthread_join(thread->handle, NULL);
    free_thread(thread);
}

void Platform_lock(Platform_Lock* lock)
{
    pthread_mutex_lock(&lock->value);
}

void Platform_unlock(Platform_Lock* lock)
{
    pthread_mutex_unlock(&lock->value);
}

void Platform_condition_wait(Platform_Condition* condition, Platform_Lock* lock)
{
    pthread_cond_wait(&condition->value, &lock->value);
}

void Platform_condition_signal(Platform_Condition* condition)
{
    pthread_cond_signal(&condition->value);
}

long Platform_atomic_load(const Platform_Atomic* atomic)
{
    return __atomic_load_n(&atomic->value, __ATOMIC_ACQUIRE);
}

void Platform_atomic_store(Platform_Atomic* atomic, long value)
{
    __atomic_store_n(&atomic->value, value, __ATOMIC_SEQ_CST);
}

long Platform_atomic_exchange(Platform_Atomic* atomic, long value)
{
    return __atomic_exchange_n(&atomic->value, value, __ATOMIC_SEQ_CST);
}

long Platform_atomic_or(Platform_Atomic* atomic, long bits)
{
    return __atomic_fetch_or(&atomic->value, bits, __ATOMIC_SEQ_CST);
}

FILE* Platform_open_file(const char* path, const char* mode)
{
    return fopen(path, mode);
}

bool Platform_is_path_length_valid(const char* path)
{
    return strlen(path) < PATH_MAX;
}

bool Platform_is_file(const char* path)
{
    struct stat status;
    return stat(path, &status) == 0 && !S_ISDIR(status.st_mode);
}

void Platform_create_folder(const char* path)
{
    mkdir(path, FOLDER_PERMISSIONS);
}

char* Platform_get_app_data_folder(void)
{
#ifndef __APPLE__
    const char* config = getenv("XDG_CONFIG_HOME");
    if (config != NULL && config[0] == '/')
    {
        return string_copy(config);
    }
#endif

    const char* home = getenv("HOME");
    return string_format("%s/" SETTINGS_FOLDER, home != NULL ? home : "");
}

bool Platform_set_refresh_rate(int refresh_rate)
{
    (void)refresh_rate;
    return false;
}

const uint8_t* Platform_get_resource(int resource_id, const char* type, size_t* size)
{
    for (size_t i = 0; i < Embedded_resources_count; i++)
    {
        const EmbeddedResource* resource = &Embedded_resources[i];
        if (resource->id == resource_id && strcmp(resource->type, type) == 0)
        {
            *size = resource->size;
            return resource->data;
        }
    }

    *size = 0;
    return NULL;
}
