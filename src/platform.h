#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>

#ifndef _WIN32
#include <pthread.h>
#endif

// What the emulator needs from the operating system: clock, waits, threads, locks, atomic values, files and resources:
// platform_windows.c, and platform_posix.c for Linux and macOS

#define PLATFORM_TICKS_PER_SECOND      10000000LL // The same on every system
#define PLATFORM_TICKS_PER_MILLISECOND (PLATFORM_TICKS_PER_SECOND / 1000)

typedef struct Platform_Thread Platform_Thread;

typedef void (*Platform_ThreadFunction)(void* data);

#ifdef _WIN32

// Both are the size of a pointer (SRWLOCK and CONDITION_VARIABLE)
typedef struct
{
    void* value;
} Platform_Lock;

typedef struct
{
    void* value;
} Platform_Condition;

#define PLATFORM_LOCK_INIT      { NULL }
#define PLATFORM_CONDITION_INIT { NULL }

#else

typedef struct
{
    pthread_mutex_t value;
} Platform_Lock;

typedef struct
{
    pthread_cond_t value;
} Platform_Condition;

#define PLATFORM_LOCK_INIT      { PTHREAD_MUTEX_INITIALIZER }
#define PLATFORM_CONDITION_INIT { PTHREAD_COND_INITIALIZER }

#endif

// A flag, or several in its bits, that a thread sets for another one. What a thread wrote before setting it is visible to the thread that sees it
// set, on every processor (volatile doesn't guarantee it on ARM)
typedef struct
{
    volatile long value;
} Platform_Atomic;

// A clock that never goes back, only useful to measure times
int64_t Platform_get_ticks(void);

// Waits as little as the system can without using the CPU, usually between 0.5 and 1 ms. Only for the emulation thread
void Platform_wait_briefly(void);

// For the loops that wait without sleeping
void Platform_pause_cpu(void);

// Returns NULL if the thread can't be created
Platform_Thread* Platform_thread_start(Platform_ThreadFunction function, void* data);

// Waits for the thread to end and frees it. Returns false if it's still running after that time: it's left alone, and can't be used again
bool Platform_thread_wait(Platform_Thread* thread, int milliseconds);

// The same without a limit, for the thread that owns the windows: it answers the messages sent to them meanwhile. The driver can
// send them from the other thread when it shows a frame (DXGI does), and blocks it until they are answered
void Platform_thread_wait_from_window(Platform_Thread* thread);

// The locks aren't recursive
void Platform_lock(Platform_Lock* lock);
void Platform_unlock(Platform_Lock* lock);

// Releases the lock while it waits, and takes it again before returning. It can also return without a signal
void Platform_condition_wait(Platform_Condition* condition, Platform_Lock* lock);
void Platform_condition_signal(Platform_Condition* condition);

long Platform_atomic_load(const Platform_Atomic* atomic);
void Platform_atomic_store(Platform_Atomic* atomic, long value);

// Both return the value it had
long Platform_atomic_exchange(Platform_Atomic* atomic, long value);
long Platform_atomic_or(Platform_Atomic* atomic, long bits);

// The paths are UTF-8

// As fopen
FILE* Platform_open_file(const char* path, const char* mode);

// If it isn't too long for the system
bool Platform_is_path_length_valid(const char* path);

// False for a folder
bool Platform_is_file(const char* path);

// Does nothing if it already exists
void Platform_create_folder(const char* path);

// The folder where the applications keep their settings. The caller frees it
char* Platform_get_app_data_folder(void);

// Of the primary monitor, for the whole system. Only for the main thread. Returns false if it can't be changed: only Windows can for now
bool Platform_set_refresh_rate(int refresh_rate);

// Called by File_get_resource. Returns NULL if it's missing
const uint8_t* Platform_get_resource(int resource_id, const char* type, size_t* size);

#endif
