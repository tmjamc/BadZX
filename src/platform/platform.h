#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#ifndef _WIN32
#include <pthread.h>
#endif

// What the emulator needs from the operating system, except the windows (GLFW) and the sound (miniaudio): platform_windows.c, and
// platform_posix.c for Linux and macOS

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

// Returns false to stop the list
typedef bool (*Platform_FolderFunction)(void* data, const char* name, bool folder, bool hidden, uint64_t size, time_t time);

typedef enum
{
    PLATFORM_VOLUME_UNKNOWN,
    PLATFORM_VOLUME_REMOVABLE,
    PLATFORM_VOLUME_HARD_DISK,
    PLATFORM_VOLUME_NETWORK,
    PLATFORM_VOLUME_CD_DVD,
    PLATFORM_VOLUME_MEMORY,
    PLATFORM_VOLUME_KIND_COUNT
} Platform_VolumeKind;

typedef struct
{
    char* path;
    char* name; // For the user
    Platform_VolumeKind kind;
} Platform_Volume;

typedef enum
{
    PLATFORM_USER_FOLDER_HOME,
    PLATFORM_USER_FOLDER_DESKTOP,
    PLATFORM_USER_FOLDER_DOCUMENTS,
    PLATFORM_USER_FOLDER_DOWNLOADS,
    PLATFORM_USER_FOLDER_PICTURES,
    PLATFORM_USER_FOLDER_MUSIC,
    PLATFORM_USER_FOLDER_VIDEOS,
    PLATFORM_USER_FOLDER_COUNT
} Platform_UserFolder;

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

// To read and write parts of a file that exists. Meanwhile, no other BadZX can open it with this function, nor write to it any program of Windows.
// Returns NULL if it can't be written, or if another one got it before
FILE* Platform_open_file_to_change(const char* path);

// Doesn't return until what was written to the file is on the disk, also if the power goes off. Returns false if it could not be written
bool Platform_flush_file(FILE* file);

// Also with files of more than 2 GB. The length is -1 if it can't be known
bool Platform_seek_file(FILE* file, int64_t position);
int64_t Platform_get_file_length(FILE* file);

// Puts a file in the place of another one of the same folder, or gives it that name if there is none. The new file keeps the permissions of the
// old one, which is never left half written. Returns false (and nothing changes) if it can't, or if that would replace more than the
// contents: a link, or a file of another user
bool Platform_replace_file(const char* path, const char* new_file);

void Platform_delete_file(const char* path);

// Cuts the end of a file. Returns false if it can't
bool Platform_truncate_file(const char* path, long length);

// If it isn't too long for the system
bool Platform_is_path_length_valid(const char* path);

// False for a folder
bool Platform_is_file(const char* path);
bool Platform_is_folder(const char* path);

// Does nothing if it already exists
void Platform_create_folder(const char* path);

// Calls the function with each file and folder in it, in any order and without "." and "..", until it returns false
void Platform_list_folder(const char* path, Platform_FolderFunction function, void* data);

// Local date and time, without the seconds, in the format of the user. The caller frees it
char* Platform_format_date(time_t time);

// The disks. The caller frees their texts. Returns how many there are. It can take a while, for a job
int Platform_get_volumes(Platform_Volume* volumes, int max_count);

// The caller frees it. Returns NULL if the system doesn't have it
char* Platform_get_user_folder(Platform_UserFolder folder);

// Of a Unicode character of any alphabet: the functions of the C library only change the ASCII letters
uint32_t Platform_lower_case(uint32_t character);

// The whole path of a file given in the command line, in UTF-8, as the arguments of main have other letters on Windows. The file can be missing.
// The caller frees it. Call it before GLFW starts, which changes the current folder on macOS
char* Platform_get_argument_path(char** arguments, int index);

// The folder where the applications keep their settings. The caller frees it
char* Platform_get_app_data_folder(void);

// The one of the program (or of the files of its .app on macOS), without a separator at its end. The caller frees it.
// Returns NULL if the system doesn't tell it
char* Platform_get_program_folder(void);

// Opens a page of the disk in the browser. Returns false if it can't. It can take a while, for a job
bool Platform_open_in_browser(const char* path);

// Two clicks, with the time and the distance between them, that are a double click for the user
bool Platform_is_double_click(int64_t ticks, int distance_x, int distance_y);

// Shows again the pointer of the system out of the windows, which GLFW doesn't do on Windows
void Platform_show_pointer(void);

// Before the emulation starts. Returns false if it isn't possible
bool Platform_raise_priority(void);

// While it's true the system doesn't sleep nor turn off the monitor. On Linux, only if the desktop accepts it
void Platform_keep_awake(bool awake);

// An error after which the application can't go on: a message box, but on Linux only the standard error output
void Platform_show_error(const char* message);

// Before the first printf. A window application of Windows has no console of its own: unless its output goes to a file or a pipe, it
// goes to the console the application was started from
void Platform_attach_console(void);

// Only on Windows for now
bool Platform_can_set_refresh_rate(void);

// Of the primary monitor, for the whole system. Only for the main thread. Returns false if it can't be changed
bool Platform_set_refresh_rate(int refresh_rate);

// Called by File_get_resource. Returns NULL if it's missing
const uint8_t* Platform_get_resource(int resource_id, const char* type, size_t* size);

#endif
