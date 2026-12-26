#include "platform.h"

#include <stdlib.h>
#include <windows.h>
#include <shlobj.h>
#include "code_page.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

struct Platform_Thread
{
    HANDLE handle;
    Platform_ThreadFunction function;
    void* data;
};

_Static_assert(sizeof(Platform_Lock) == sizeof(SRWLOCK), "Platform_Lock must be a SRWLOCK");
_Static_assert(sizeof(Platform_Condition) == sizeof(CONDITION_VARIABLE), "Platform_Condition must be a CONDITION_VARIABLE");

int64_t Platform_get_ticks(void)
{
    static int64_t frequency = 0; // It never changes, so it doesn't matter if two threads read it at once

    if (frequency == 0)
    {
        LARGE_INTEGER value;
        QueryPerformanceFrequency(&value);
        frequency = value.QuadPart;
    }

    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);

    if (frequency == PLATFORM_TICKS_PER_SECOND)
    {
        return counter.QuadPart;
    }

    // The seconds apart, so the multiplication doesn't overflow
    return counter.QuadPart / frequency * PLATFORM_TICKS_PER_SECOND + counter.QuadPart % frequency * PLATFORM_TICKS_PER_SECOND / frequency;
}

void Platform_wait_briefly(void)
{
    static HANDLE timer = NULL; // Windows closes it when the application ends

    if (timer == NULL)
    {
        timer = CreateWaitableTimerEx(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }

    // 100 ns (theoretically)
    const LARGE_INTEGER due_time = { .QuadPart = -1 };
    SetWaitableTimer(timer, &due_time, 0, NULL, NULL, FALSE);
    WaitForSingleObject(timer, INFINITE);
}

void Platform_pause_cpu(void)
{
    YieldProcessor();
}

static DWORD WINAPI thread_run(void* param)
{
    const Platform_Thread* thread = param;
    thread->function(thread->data);
    return 0;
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
    thread->handle = CreateThread(NULL, 0, thread_run, thread, 0, NULL);
    if (thread->handle == NULL)
    {
        free(thread);
        return NULL;
    }

    return thread;
}

bool Platform_thread_wait(Platform_Thread* thread, int milliseconds)
{
    const bool ended = WaitForSingleObject(thread->handle, (DWORD)milliseconds) == WAIT_OBJECT_0;
    CloseHandle(thread->handle);

    // A thread that is still running may not have read it yet
    if (ended)
    {
        free(thread);
    }

    return ended;
}

void Platform_thread_wait_from_window(Platform_Thread* thread)
{
    while (MsgWaitForMultipleObjectsEx(1, &thread->handle, INFINITE, QS_SENDMESSAGE, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1)
    {
        MSG msg;
        PeekMessage(&msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }

    CloseHandle(thread->handle);
    free(thread);
}

void Platform_lock(Platform_Lock* lock)
{
    AcquireSRWLockExclusive((SRWLOCK*)lock);
}

void Platform_unlock(Platform_Lock* lock)
{
    ReleaseSRWLockExclusive((SRWLOCK*)lock);
}

void Platform_condition_wait(Platform_Condition* condition, Platform_Lock* lock)
{
    SleepConditionVariableSRW((CONDITION_VARIABLE*)condition, (SRWLOCK*)lock, INFINITE, 0);
}

void Platform_condition_signal(Platform_Condition* condition)
{
    WakeConditionVariable((CONDITION_VARIABLE*)condition);
}

long Platform_atomic_load(const Platform_Atomic* atomic)
{
    return ReadAcquire(&atomic->value);
}

void Platform_atomic_store(Platform_Atomic* atomic, long value)
{
    InterlockedExchange(&atomic->value, value);
}

long Platform_atomic_exchange(Platform_Atomic* atomic, long value)
{
    return InterlockedExchange(&atomic->value, value);
}

long Platform_atomic_or(Platform_Atomic* atomic, long bits)
{
    return InterlockedOr(&atomic->value, bits);
}

FILE* Platform_open_file(const char* path, const char* mode)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    wchar_t* wide_mode = Code_page_utf8_to_wide(mode);
    FILE* file = wide_path != NULL && wide_mode != NULL ? _wfopen(wide_path, wide_mode) : NULL;
    free(wide_path);
    free(wide_mode);
    return file;
}

bool Platform_is_path_length_valid(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    const bool valid = wide_path != NULL && wcslen(wide_path) < MAX_PATH;
    free(wide_path);
    return valid;
}

bool Platform_is_file(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    const DWORD attributes = wide_path != NULL ? GetFileAttributesW(wide_path) : INVALID_FILE_ATTRIBUTES;
    free(wide_path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void Platform_create_folder(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    if (wide_path != NULL)
    {
        CreateDirectoryW(wide_path, NULL);
        free(wide_path);
    }
}

char* Platform_get_app_data_folder(void)
{
    PWSTR path;
    SHGetKnownFolderPath(&FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, NULL, &path);
    char* result = Code_page_wide_to_utf8(path);
    CoTaskMemFree(path);
    return result;
}

bool Platform_set_refresh_rate(int refresh_rate)
{
    DEVMODEA mode = { .dmSize = sizeof(mode) };
    if (!EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &mode))
    {
        return false;
    }

    mode.dmDisplayFrequency = (DWORD)refresh_rate;
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    return ChangeDisplaySettingsA(&mode, CDS_UPDATEREGISTRY) == DISP_CHANGE_SUCCESSFUL;
}

const uint8_t* Platform_get_resource(int resource_id, const char* type, size_t* size)
{
    *size = 0;

    const HMODULE module = GetModuleHandleA(NULL);
    const HRSRC resource = FindResourceA(module, MAKEINTRESOURCEA(resource_id), type);
    const HGLOBAL loaded = resource != NULL ? LoadResource(module, resource) : NULL;
    const uint8_t* data = loaded != NULL ? LockResource(loaded) : NULL;

    if (data != NULL)
    {
        *size = SizeofResource(module, resource);
    }

    return data;
}
