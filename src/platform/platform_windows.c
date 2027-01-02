#include "platform.h"

#include <share.h>
#include <stdlib.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include "code_page.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define DRIVES_SIZE         512
#define DATE_SIZE           128
#define FILETIME_PER_SECOND 10000000ULL
#define FILETIME_UNIX_EPOCH 11644473600LL // Seconds from 1601

struct Platform_Thread
{
    HANDLE handle;
    Platform_ThreadFunction function;
    void* data;
};

_Static_assert(sizeof(Platform_Lock) == sizeof(SRWLOCK), "Platform_Lock must be a SRWLOCK");
_Static_assert(sizeof(Platform_Condition) == sizeof(CONDITION_VARIABLE), "Platform_Condition must be a CONDITION_VARIABLE");

// Of <io.h>, which can't be included: the compiler finds the io.h of BadZX
intptr_t __cdecl _get_osfhandle(int file);

static DWORD WINAPI thread_run(void* param)
{
    const Platform_Thread* thread = param;
    thread->function(thread->data);
    return 0;
}

static Platform_VolumeKind get_volume_kind(const wchar_t* drive)
{
    switch (GetDriveTypeW(drive))
    {
        case DRIVE_REMOVABLE:
            return PLATFORM_VOLUME_REMOVABLE;
        case DRIVE_FIXED:
            return PLATFORM_VOLUME_HARD_DISK;
        case DRIVE_REMOTE:
            return PLATFORM_VOLUME_NETWORK;
        case DRIVE_CDROM:
            return PLATFORM_VOLUME_CD_DVD;
        case DRIVE_RAMDISK:
            return PLATFORM_VOLUME_MEMORY;
        default:
            return PLATFORM_VOLUME_UNKNOWN;
    }
}

static char* get_known_folder(const KNOWNFOLDERID* id)
{
    PWSTR path;
    SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, NULL, &path);
    char* result = Code_page_wide_to_utf8(path);
    CoTaskMemFree(path);
    return result;
}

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

FILE* Platform_open_file_to_change(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    FILE* file = wide_path != NULL ? _wfsopen(wide_path, L"r+b", _SH_DENYWR) : NULL;
    free(wide_path);
    return file;
}

bool Platform_seek_file(FILE* file, int64_t position)
{
    return _fseeki64(file, position, SEEK_SET) == 0;
}

int64_t Platform_get_file_length(FILE* file)
{
    return _fseeki64(file, 0, SEEK_END) == 0 ? _ftelli64(file) : -1;
}

bool Platform_flush_file(FILE* file)
{
    if (fflush(file) != 0)
    {
        return false;
    }

    // Some network drives can't do it
    return FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file))) || GetLastError() == ERROR_INVALID_FUNCTION || GetLastError() == ERROR_NOT_SUPPORTED;
}

bool Platform_replace_file(const char* path, const char* new_file)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    wchar_t* wide_new_file = Code_page_utf8_to_wide(new_file);
    bool replaced = false;

    if (wide_path != NULL && wide_new_file != NULL)
    {
        const DWORD attributes = GetFileAttributesW(wide_path);
        const bool is_link = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

        // ReplaceFile keeps the permissions and the attributes, but it needs a file to replace, and some drives don't have it
        replaced = !is_link && (ReplaceFileW(wide_path, wide_new_file, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, NULL, NULL) ||
            MoveFileExW(wide_new_file, wide_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH));
    }

    free(wide_path);
    free(wide_new_file);
    return replaced;
}

void Platform_delete_file(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    if (wide_path != NULL)
    {
        DeleteFileW(wide_path);
    }
    free(wide_path);
}

bool Platform_truncate_file(const char* path, long length)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    const HANDLE file = wide_path != NULL ? CreateFileW(wide_path, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    free(wide_path);
    if (file == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    const LARGE_INTEGER end = { .QuadPart = length };
    const bool truncated = SetFilePointerEx(file, end, NULL, FILE_BEGIN) && SetEndOfFile(file);
    CloseHandle(file);
    return truncated;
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

bool Platform_is_folder(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    const DWORD attributes = wide_path != NULL ? GetFileAttributesW(wide_path) : INVALID_FILE_ATTRIBUTES;
    free(wide_path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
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

void Platform_list_folder(const char* path, Platform_FolderFunction function, void* data)
{
    char* pattern = string_format("%s\\*", path);
    wchar_t* wide_pattern = pattern != NULL ? Code_page_utf8_to_wide(pattern) : NULL;
    free(pattern);
    if (wide_pattern == NULL)
    {
        return;
    }

    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW(wide_pattern, &found);
    free(wide_pattern);
    if (search == INVALID_HANDLE_VALUE)
    {
        return;
    }

    bool more = true;
    do
    {
        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0)
        {
            continue;
        }

        const bool folder = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const bool hidden = (found.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
        const uint64_t size = ((uint64_t)found.nFileSizeHigh << 32) | found.nFileSizeLow;
        const uint64_t file_time = ((uint64_t)found.ftLastWriteTime.dwHighDateTime << 32) | found.ftLastWriteTime.dwLowDateTime;

        char* name = Code_page_wide_to_utf8(found.cFileName);
        more = name != NULL && function(data, name, folder, hidden, size, (time_t)(file_time / FILETIME_PER_SECOND) - FILETIME_UNIX_EPOCH);
        free(name);
    }
    while (more && FindNextFileW(search, &found));

    FindClose(search);
}

char* Platform_format_date(time_t time)
{
    const uint64_t ticks = (uint64_t)(time + FILETIME_UNIX_EPOCH) * FILETIME_PER_SECOND;
    const FILETIME file_time = { (DWORD)ticks, (DWORD)(ticks >> 32) };
    SYSTEMTIME utc;
    SYSTEMTIME local;
    if (!FileTimeToSystemTime(&file_time, &utc) || !SystemTimeToTzSpecificLocalTime(NULL, &utc, &local))
    {
        return string_copy("");
    }

    wchar_t text[DATE_SIZE];
    int length = GetDateFormatW(LOCALE_USER_DEFAULT, DATE_SHORTDATE, &local, NULL, text, DATE_SIZE);
    length = length > 0 ? length - 1 : 0;
    text[length++] = L' ';
    if (!GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &local, NULL, text + length, DATE_SIZE - length))
    {
        text[length] = L'\0';
    }
    return Code_page_wide_to_utf8(text);
}

int Platform_get_volumes(Platform_Volume* volumes, int max_count)
{
    wchar_t drives[DRIVES_SIZE];
    const DWORD length = GetLogicalDriveStringsW(DRIVES_SIZE, drives);
    if (length == 0 || length > DRIVES_SIZE)
    {
        return 0;
    }

    // Without a message for a drive that has no disk
    const UINT old_mode = SetErrorMode(SEM_FAILCRITICALERRORS);

    int count = 0;
    for (const wchar_t* drive = drives; *drive && count < max_count; drive += wcslen(drive) + 1)
    {
        wchar_t wide_label[MAX_PATH] = L"";
        GetVolumeInformationW(drive, wide_label, MAX_PATH, NULL, NULL, NULL, NULL, 0);
        char* label = Code_page_wide_to_utf8(wide_label);

        volumes[count].path = Code_page_wide_to_utf8(drive);
        volumes[count].name = string_format("%s (%c%c)", label != NULL && label[0] ? label : "Local Disk", (char)drive[0], (char)drive[1]);
        volumes[count].kind = get_volume_kind(drive);
        count++;

        free(label);
    }

    SetErrorMode(old_mode);
    return count;
}

char* Platform_get_user_folder(Platform_UserFolder folder)
{
    static const KNOWNFOLDERID* const FOLDERS[PLATFORM_USER_FOLDER_COUNT] =
    {
        [PLATFORM_USER_FOLDER_HOME]      = &FOLDERID_Profile,
        [PLATFORM_USER_FOLDER_DESKTOP]   = &FOLDERID_Desktop,
        [PLATFORM_USER_FOLDER_DOCUMENTS] = &FOLDERID_Documents,
        [PLATFORM_USER_FOLDER_DOWNLOADS] = &FOLDERID_Downloads,
        [PLATFORM_USER_FOLDER_PICTURES]  = &FOLDERID_Pictures,
        [PLATFORM_USER_FOLDER_MUSIC]     = &FOLDERID_Music,
        [PLATFORM_USER_FOLDER_VIDEOS]    = &FOLDERID_Videos
    };

    return get_known_folder(FOLDERS[folder]);
}

char* Platform_get_app_data_folder(void)
{
    return get_known_folder(&FOLDERID_RoamingAppData);
}

uint32_t Platform_lower_case(uint32_t character)
{
    // CharLowerW takes a character instead of a text when the pointer is below 0x10000
    return character < 0x10000 ? (uint32_t)(uintptr_t)CharLowerW((LPWSTR)(uintptr_t)character) : character;
}

char* Platform_get_argument_path(char** arguments, int index)
{
    (void)arguments;

    int count;
    wchar_t** wide_arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide_arguments == NULL)
    {
        return NULL;
    }

    char* result = NULL;
    const DWORD size = index < count ? GetFullPathNameW(wide_arguments[index], 0, NULL, NULL) : 0;
    wchar_t* path = size > 0 ? malloc(size * sizeof(wchar_t)) : NULL;
    if (path != NULL && GetFullPathNameW(wide_arguments[index], size, path, NULL) > 0)
    {
        result = Code_page_wide_to_utf8(path);
    }

    free(path);
    LocalFree(wide_arguments);
    return result;
}

char* Platform_get_program_folder(void)
{
    wchar_t path[MAX_PATH + 1];
    const DWORD length = GetModuleFileNameW(NULL, path, MAX_PATH + 1);
    wchar_t* separator = length > 0 && length <= MAX_PATH ? wcsrchr(path, L'\\') : NULL;
    if (separator == NULL)
    {
        return NULL;
    }

    *separator = L'\0';
    return Code_page_wide_to_utf8(path);
}

bool Platform_open_in_browser(const char* path)
{
    wchar_t* wide_path = Code_page_utf8_to_wide(path);
    if (wide_path == NULL)
    {
        return false;
    }

    const HRESULT result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool opened = (INT_PTR)ShellExecuteW(NULL, L"open", wide_path, NULL, NULL, SW_SHOWNORMAL) > 32;
    if (SUCCEEDED(result))
    {
        CoUninitialize();
    }

    free(wide_path);
    return opened;
}

bool Platform_is_double_click(int64_t ticks, int distance_x, int distance_y)
{
    return ticks <= GetDoubleClickTime() * PLATFORM_TICKS_PER_MILLISECOND &&
        abs(distance_x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 && abs(distance_y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
}

void Platform_show_pointer(void)
{
    SetCursor(LoadCursor(NULL, IDC_ARROW));
}

bool Platform_raise_priority(void)
{
    return SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);
}

void Platform_keep_awake(bool awake)
{
    SetThreadExecutionState(awake ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED : ES_CONTINUOUS);
}

void Platform_show_error(const char* message)
{
    wchar_t* wide_message = Code_page_utf8_to_wide(message);
    if (wide_message != NULL)
    {
        MessageBoxW(NULL, wide_message, NULL, MB_OK | MB_ICONERROR);
        free(wide_message);
    }
}

void Platform_attach_console(void)
{
    // A console handle inherited from the console can't be written without attaching to it
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    const DWORD output_type = (output == NULL || output == INVALID_HANDLE_VALUE) ? FILE_TYPE_UNKNOWN : GetFileType(output);
    if (output_type != FILE_TYPE_DISK && output_type != FILE_TYPE_PIPE && AttachConsole(ATTACH_PARENT_PROCESS))
    {
        freopen("CONOUT$", "w", stdout);
    }
}

bool Platform_can_set_refresh_rate(void)
{
    return true;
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
