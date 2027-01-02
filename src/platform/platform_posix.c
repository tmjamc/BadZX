#include "platform.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#ifdef __APPLE__
#include <xlocale.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <mach-o/dyld.h>
#include <sys/mount.h>
#else
#include <dlfcn.h>
#include <mntent.h>
#endif
#include "embedded_resources.h"
#include "str.h"

// Linux and macOS

#define NANOSECONDS_PER_SECOND 1000000000LL
#define NANOSECONDS_PER_TICK   (NANOSECONDS_PER_SECOND / PLATFORM_TICKS_PER_SECOND)
#define BRIEF_WAIT_NANOSECONDS 500000
#define FOLDER_PERMISSIONS     0755
#define DATE_SIZE              128
#define MOUNT_SIZE             (PATH_MAX * 2)
#define VOLUMES_FOLDER         "/Volumes"
#define APP_PROGRAM_FOLDER     ".app/Contents/MacOS"

#define DOUBLE_CLICK_TICKS     (PLATFORM_TICKS_PER_SECOND / 2)
#define DOUBLE_CLICK_DISTANCE  4
#define OPENER_WAIT_MS         3000
#define OPENER_CHECK_MS        20

// Of dbus-protocol.h and dbus-shared.h
#define DBUS_BUS_SESSION       0
#define DBUS_TYPE_STRING       's'
#define DBUS_TYPE_INVALID      0

#ifdef __APPLE__
#define SETTINGS_FOLDER "Library/Application Support"
#define OPENER          "open"
#else
#define SETTINGS_FOLDER ".config"
#define OPENER          "xdg-open"
#endif

extern char** environ;

struct Platform_Thread
{
    pthread_t handle;
    Platform_ThreadFunction function;
    void* data;
    pthread_mutex_t lock; // For the two fields below
    pthread_cond_t ended_condition;
    bool ended;
};

#pragma region Clock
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
#pragma endregion

#pragma region Threads, locks and atomics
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
#pragma endregion

#pragma region Files
FILE* Platform_open_file(const char* path, const char* mode)
{
    return fopen(path, mode);
}

FILE* Platform_open_file_to_change(const char* path)
{
    FILE* file = fopen(path, "r+b");
    if (file == NULL)
    {
        return NULL;
    }

    // The programs started from here, as the browser, would keep the lock. Some network folders have no locks
    fcntl(fileno(file), F_SETFD, FD_CLOEXEC);
    if (flock(fileno(file), LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK)
    {
        fclose(file);
        return NULL;
    }

    return file;
}

bool Platform_seek_file(FILE* file, int64_t position)
{
    return fseeko(file, (off_t)position, SEEK_SET) == 0;
}

int64_t Platform_get_file_length(FILE* file)
{
    return fseeko(file, 0, SEEK_END) == 0 ? (int64_t)ftello(file) : -1;
}

bool Platform_flush_file(FILE* file)
{
    // Some file systems can't do it
    return fflush(file) == 0 && (fsync(fileno(file)) == 0 || errno == EINVAL || errno == ENOTSUP);
}

bool Platform_replace_file(const char* path, const char* new_file)
{
    struct stat status;
    if (lstat(path, &status) == 0)
    {
        // rename only needs the permissions of the folder, so it would also replace a read-only file
        if (!S_ISREG(status.st_mode) || status.st_nlink > 1 || status.st_uid != geteuid() || access(path, W_OK) != 0 ||
            chmod(new_file, status.st_mode & 07777) != 0)
        {
            return false;
        }
    }

    return rename(new_file, path) == 0;
}

void Platform_delete_file(const char* path)
{
    unlink(path);
}

bool Platform_truncate_file(const char* path, long length)
{
    return truncate(path, length) == 0;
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
#pragma endregion

#pragma region Folders
// macOS can also hide a file without a dot in its name
static bool is_hidden(const char* name, const struct stat* status)
{
#ifdef __APPLE__
    if ((status->st_flags & UF_HIDDEN) != 0)
    {
        return true;
    }
#else
    (void)status;
#endif

    return name[0] == '.';
}

#ifdef __APPLE__

static CFStringRef create_cf_string(const char* text)
{
    return CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
}

// A name can have its accents as characters of their own after the letters. They are put together to draw the name, which still opens the
// same file: the disks of macOS take both forms as the same name. Others may not, so the name stays as it is when it isn't the same file
static void join_accents(int folder, const char* name, const struct stat* status, char* joined, size_t size)
{
    snprintf(joined, size, "%s", name);

    CFStringRef original = create_cf_string(name);
    CFMutableStringRef string = original != NULL ? CFStringCreateMutableCopy(NULL, 0, original) : NULL;
    if (string != NULL)
    {
        CFStringNormalize(string, kCFStringNormalizationFormC);

        struct stat joined_status;
        if (!CFStringGetCString(string, joined, (CFIndex)size, kCFStringEncodingUTF8)
            || (strcmp(joined, name) != 0 && (fstatat(folder, joined, &joined_status, 0) != 0
                || joined_status.st_ino != status->st_ino || joined_status.st_dev != status->st_dev)))
        {
            snprintf(joined, size, "%s", name);
        }

        CFRelease(string);
    }

    if (original != NULL)
    {
        CFRelease(original);
    }
}

#endif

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

bool Platform_is_folder(const char* path)
{
    struct stat status;
    return stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

void Platform_list_folder(const char* path, Platform_FolderFunction function, void* data)
{
    DIR* folder = opendir(path);
    if (folder == NULL)
    {
        return;
    }

    bool more = true;
    const struct dirent* entry;
    while (more && (entry = readdir(folder)) != NULL)
    {
        // Follows the links. Without the broken ones, and the devices, pipes and sockets
        struct stat status;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0
            || fstatat(dirfd(folder), entry->d_name, &status, 0) != 0
            || (!S_ISDIR(status.st_mode) && !S_ISREG(status.st_mode)))
        {
            continue;
        }

        const char* name = entry->d_name;
#ifdef __APPLE__
        char joined[PATH_MAX];
        join_accents(dirfd(folder), entry->d_name, &status, joined, sizeof(joined));
        name = joined;
#endif

        more = function(data, name, S_ISDIR(status.st_mode), is_hidden(name, &status), (uint64_t)status.st_size, status.st_mtime);
    }

    closedir(folder);
}
#pragma endregion

#pragma region Dates and texts
#ifndef __APPLE__
static locale_t date_locale;
#endif
static locale_t case_locale;
static pthread_once_t locales_once = PTHREAD_ONCE_INIT;

// Apart from the locale of the program, which stays the one of C: the numbers of the settings must have a point
static void init_locales(void)
{
#ifndef __APPLE__
    date_locale = newlocale(LC_TIME_MASK | LC_CTYPE_MASK, "", (locale_t)0);
    if (date_locale == (locale_t)0)
    {
        date_locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    }
#endif

    // The one of the user can be C, which only knows the ASCII letters
    static const char* const UTF8_LOCALES[] = { "C.UTF-8", "en_US.UTF-8", "" };
    for (size_t i = 0; i < sizeof(UTF8_LOCALES) / sizeof(UTF8_LOCALES[0]) && case_locale == (locale_t)0; i++)
    {
        case_locale = newlocale(LC_CTYPE_MASK, UTF8_LOCALES[i], (locale_t)0);
    }
    if (case_locale == (locale_t)0)
    {
        case_locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    }
}

#ifdef __APPLE__

static CFDateFormatterRef date_formatter;

static void init_date_formatter(void)
{
    CFLocaleRef locale = CFLocaleCopyCurrent();
    date_formatter = CFDateFormatterCreate(NULL, locale, kCFDateFormatterShortStyle, kCFDateFormatterShortStyle);
    CFRelease(locale);
}

// The C library doesn't know the format of the user when the program is started from Finder, without LANG
char* Platform_format_date(time_t time)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, init_date_formatter);

    char text[DATE_SIZE] = "";
    CFStringRef string = date_formatter != NULL
        ? CFDateFormatterCreateStringWithAbsoluteTime(NULL, date_formatter, (CFAbsoluteTime)time - kCFAbsoluteTimeIntervalSince1970)
        : NULL;
    if (string != NULL)
    {
        if (!CFStringGetCString(string, text, sizeof(text), kCFStringEncodingUTF8))
        {
            text[0] = '\0';
        }
        CFRelease(string);
    }
    return string_copy(text);
}

#else

char* Platform_format_date(time_t time)
{
    pthread_once(&locales_once, init_locales);

    struct tm local;
    char text[DATE_SIZE];
    if (localtime_r(&time, &local) == NULL || strftime_l(text, sizeof(text), "%x %H:%M", &local, date_locale) == 0)
    {
        return string_copy("");
    }
    return string_copy(text);
}

#endif

uint32_t Platform_lower_case(uint32_t character)
{
    pthread_once(&locales_once, init_locales);
    return (uint32_t)towlower_l((wint_t)character, case_locale);
}
#pragma endregion

#pragma region Volumes, and folders of the user and of BadZX
static bool add_volume(Platform_Volume* volumes, int* count, int max_count, const char* path, const char* name, Platform_VolumeKind kind)
{
    // Another disk can be mounted on the same folder
    for (int i = 0; i < *count; i++)
    {
        if (volumes[i].path != NULL && strcmp(volumes[i].path, path) == 0)
        {
            return true;
        }
    }

    if (*count >= max_count)
    {
        return false;
    }

    volumes[*count].path = string_copy(path);
    volumes[*count].name = string_copy(name);
    volumes[*count].kind = kind;
    (*count)++;
    return true;
}

#ifdef __APPLE__

int Platform_get_volumes(Platform_Volume* volumes, int max_count)
{
    int count = 0;

    // The disk of the system is there too, as a link to the root
    DIR* folder = opendir(VOLUMES_FOLDER);
    const struct dirent* entry;
    while (folder != NULL && (entry = readdir(folder)) != NULL)
    {
        char path[PATH_MAX];
        char real_path[PATH_MAX];
        struct statfs status;
        snprintf(path, sizeof(path), VOLUMES_FOLDER "/%s", entry->d_name);
        if (entry->d_name[0] == '.' || realpath(path, real_path) == NULL || statfs(real_path, &status) != 0)
        {
            continue;
        }

        Platform_VolumeKind kind = PLATFORM_VOLUME_REMOVABLE;
        if (strcmp(real_path, "/") == 0)
        {
            kind = PLATFORM_VOLUME_HARD_DISK;
        }
        else if ((status.f_flags & MNT_LOCAL) == 0)
        {
            kind = PLATFORM_VOLUME_NETWORK;
        }
        else if (strcmp(status.f_fstypename, "cd9660") == 0 || strcmp(status.f_fstypename, "udf") == 0)
        {
            kind = PLATFORM_VOLUME_CD_DVD;
        }

        if (!add_volume(volumes, &count, max_count, real_path, entry->d_name, kind))
        {
            break;
        }
    }

    if (folder != NULL)
    {
        closedir(folder);
    }

    if (count == 0)
    {
        add_volume(volumes, &count, max_count, "/", "/", PLATFORM_VOLUME_HARD_DISK);
    }
    return count;
}

#else

static const char* get_last_name(const char* path)
{
    const char* separator = strrchr(path, '/');
    return separator != NULL ? separator + 1 : path;
}

static bool is_in_list(const char* text, const char* const* list, size_t count)
{
    for (size_t i = 0; i < count; i++)
    {
        if (strcmp(text, list[i]) == 0)
        {
            return true;
        }
    }
    return false;
}

static Platform_VolumeKind get_volume_kind(const struct mntent* mount)
{
    static const char* const NETWORK_TYPES[] = { "nfs", "nfs4", "cifs", "smb3", "9p", "fuse.sshfs", "fuse.rclone" };
    static const char* const CD_DVD_TYPES[] = { "iso9660", "udf" };

    if (is_in_list(mount->mnt_type, NETWORK_TYPES, sizeof(NETWORK_TYPES) / sizeof(NETWORK_TYPES[0])))
    {
        return PLATFORM_VOLUME_NETWORK;
    }
    if (is_in_list(mount->mnt_type, CD_DVD_TYPES, sizeof(CD_DVD_TYPES) / sizeof(CD_DVD_TYPES[0])))
    {
        return PLATFORM_VOLUME_CD_DVD;
    }
    if (strcmp(mount->mnt_type, "tmpfs") == 0)
    {
        return PLATFORM_VOLUME_MEMORY;
    }

    // The desktop mounts the disks that are plugged in under the other two folders
    return strncmp(mount->mnt_dir, "/mnt/", 5) == 0 ? PLATFORM_VOLUME_HARD_DISK : PLATFORM_VOLUME_REMOVABLE;
}

// Reads a line as XDG_MUSIC_DIR="$HOME/Music" of the file where the desktops keep the folders of the user, whose names are translated
static char* get_xdg_folder(const char* key, const char* home)
{
    char* config = Platform_get_app_data_folder();
    char* file_name = config != NULL ? string_format("%s/user-dirs.dirs", config) : NULL;
    FILE* file = file_name != NULL ? fopen(file_name, "r") : NULL;
    free(config);
    free(file_name);
    if (file == NULL)
    {
        return NULL;
    }

    const size_t key_length = strlen(key);
    char* result = NULL;
    char line[PATH_MAX + 64];
    while (result == NULL && fgets(line, sizeof(line), file) != NULL)
    {
        const char* start = line + strspn(line, " \t");
        if (strncmp(start, key, key_length) != 0 || strncmp(start + key_length, "=\"", 2) != 0)
        {
            continue;
        }
        start += key_length + 2;

        const bool in_home = strncmp(start, "$HOME/", 6) == 0;
        if (in_home)
        {
            start += 5;
        }

        // Up to the closing quote. A backslash is before the characters that are special for the shell
        char path[sizeof(line)];
        size_t length = 0;
        for (; *start != '\0' && *start != '"' && *start != '\n'; start++)
        {
            if (*start == '\\' && start[1] != '\0')
            {
                start++;
            }
            path[length++] = *start;
        }
        path[length] = '\0';

        // Only the home means that the user doesn't have that folder
        result = in_home && length > 1 ? string_format("%s%s", home, path) : string_copy(in_home ? "" : path);
    }

    fclose(file);
    return result;
}

int Platform_get_volumes(Platform_Volume* volumes, int max_count)
{
    static const char* const FOLDERS[] = { "/media/", "/run/media/", "/mnt/" };

    int count = 0;
    add_volume(volumes, &count, max_count, "/", "File system", PLATFORM_VOLUME_HARD_DISK);

    FILE* mounts = setmntent("/proc/self/mounts", "r");
    if (mounts == NULL)
    {
        return count;
    }

    struct mntent mount;
    char buffer[MOUNT_SIZE];
    bool more = true;
    while (more && getmntent_r(mounts, &mount, buffer, sizeof(buffer)) != NULL)
    {
        for (size_t i = 0; i < sizeof(FOLDERS) / sizeof(FOLDERS[0]); i++)
        {
            if (strncmp(mount.mnt_dir, FOLDERS[i], strlen(FOLDERS[i])) != 0)
            {
                continue;
            }

            // A file can be mounted too. A network disk isn't asked, because it doesn't answer if it's disconnected
            const Platform_VolumeKind kind = get_volume_kind(&mount);
            if (kind == PLATFORM_VOLUME_NETWORK || Platform_is_folder(mount.mnt_dir))
            {
                more = add_volume(volumes, &count, max_count, mount.mnt_dir, get_last_name(mount.mnt_dir), kind);
            }
            break;
        }
    }

    endmntent(mounts);
    return count;
}

#endif

char* Platform_get_user_folder(Platform_UserFolder folder)
{
    static const char* const NAMES[PLATFORM_USER_FOLDER_COUNT] =
    {
        [PLATFORM_USER_FOLDER_HOME]      = "",
        [PLATFORM_USER_FOLDER_DESKTOP]   = "/Desktop",
        [PLATFORM_USER_FOLDER_DOCUMENTS] = "/Documents",
        [PLATFORM_USER_FOLDER_DOWNLOADS] = "/Downloads",
        [PLATFORM_USER_FOLDER_PICTURES]  = "/Pictures",
        [PLATFORM_USER_FOLDER_MUSIC]     = "/Music",
#ifdef __APPLE__
        [PLATFORM_USER_FOLDER_VIDEOS]    = "/Movies"
#else
        [PLATFORM_USER_FOLDER_VIDEOS]    = "/Videos"
#endif
    };

    const char* home = getenv("HOME");
    if (home == NULL)
    {
        return NULL;
    }

    char* path = NULL;
#ifndef __APPLE__
    static const char* const XDG_KEYS[PLATFORM_USER_FOLDER_COUNT] =
    {
        [PLATFORM_USER_FOLDER_DESKTOP]   = "XDG_DESKTOP_DIR",
        [PLATFORM_USER_FOLDER_DOCUMENTS] = "XDG_DOCUMENTS_DIR",
        [PLATFORM_USER_FOLDER_DOWNLOADS] = "XDG_DOWNLOAD_DIR",
        [PLATFORM_USER_FOLDER_PICTURES]  = "XDG_PICTURES_DIR",
        [PLATFORM_USER_FOLDER_MUSIC]     = "XDG_MUSIC_DIR",
        [PLATFORM_USER_FOLDER_VIDEOS]    = "XDG_VIDEOS_DIR"
    };

    if (XDG_KEYS[folder] != NULL)
    {
        path = get_xdg_folder(XDG_KEYS[folder], home);
    }
#endif

    if (path == NULL)
    {
        path = string_format("%s%s", home, NAMES[folder]);
    }

    if (path != NULL && !Platform_is_folder(path))
    {
        free(path);
        path = NULL;
    }
    return path;
}

char* Platform_get_argument_path(char** arguments, int index)
{
    char folder[PATH_MAX];
    if (arguments[index][0] == '/' || getcwd(folder, sizeof(folder)) == NULL)
    {
        return string_copy(arguments[index]);
    }

    return string_format("%s/%s", folder, arguments[index]);
}

char* Platform_get_program_folder(void)
{
    char path[PATH_MAX];
#ifdef __APPLE__
    uint32_t size = sizeof(path);
    if (_NSGetExecutablePath(path, &size) != 0)
    {
        return NULL;
    }
#else
    const ssize_t length = readlink("/proc/self/exe", path, sizeof(path));
    if (length <= 0 || (size_t)length >= sizeof(path))
    {
        return NULL;
    }

    path[length] = '\0';
#endif

    char* separator = strrchr(path, '/');
    if (separator == NULL)
    {
        return NULL;
    }
    *separator = '\0';

#ifdef __APPLE__
    // An application keeps its other files in another folder
    const size_t length = strlen(path);
    const size_t app_length = strlen(APP_PROGRAM_FOLDER);
    if (length > app_length && strcmp(path + length - app_length, APP_PROGRAM_FOLDER) == 0)
    {
        return string_format("%.*s/Resources", (int)(length - strlen("/MacOS")), path);
    }
#endif

    return string_copy(path);
}
#pragma endregion

#pragma region System
bool Platform_open_in_browser(const char* path)
{
    char* const arguments[] = { OPENER, (char*)path, NULL };
    pid_t process;
    if (posix_spawnp(&process, OPENER, NULL, NULL, arguments, environ) != 0)
    {
        return false;
    }

    // It usually ends at once, but it can also stay until the browser is closed
    for (int waited = 0; waited < OPENER_WAIT_MS; waited += OPENER_CHECK_MS)
    {
        int status;
        if (waitpid(process, &status, WNOHANG) == process)
        {
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        }

        const struct timespec time = { .tv_nsec = OPENER_CHECK_MS * 1000000 };
        nanosleep(&time, NULL);
    }

    return true;
}

bool Platform_is_double_click(int64_t ticks, int distance_x, int distance_y)
{
    return ticks <= DOUBLE_CLICK_TICKS && abs(distance_x) <= DOUBLE_CLICK_DISTANCE && abs(distance_y) <= DOUBLE_CLICK_DISTANCE;
}

void Platform_show_pointer(void)
{
}

// The priority of the whole program is only for the administrator. The thread of the sound asks for its own (miniaudio)
bool Platform_raise_priority(void)
{
    return true;
}

#ifdef __APPLE__

void Platform_keep_awake(bool awake)
{
    static IOPMAssertionID assertion = kIOPMNullAssertionID;

    if (awake && assertion == kIOPMNullAssertionID)
    {
        if (IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn, CFSTR("BadZX is running"), &assertion) != kIOReturnSuccess)
        {
            assertion = kIOPMNullAssertionID;
        }
    }
    else if (!awake && assertion != kIOPMNullAssertionID)
    {
        IOPMAssertionRelease(assertion);
        assertion = kIOPMNullAssertionID;
    }
}

#else

// The functions of libdbus that are used, loaded only if the system has it
typedef struct
{
    void* (*bus_get_private)(int type, void* error);
    void (*set_exit_on_disconnect)(void* connection, uint32_t exit);
    void* (*new_method_call)(const char* destination, const char* path, const char* interface, const char* method);
    void (*set_no_reply)(void* message, uint32_t no_reply);
    uint32_t (*append_args)(void* message, int first_type, ...);
    uint32_t (*send)(void* connection, void* message, uint32_t* serial);
    void (*flush)(void* connection);
    void (*message_unref)(void* message);
    void (*close)(void* connection);
    void (*connection_unref)(void* connection);
} DBus;

static bool load_dbus(DBus* dbus)
{
    void* library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (library == NULL)
    {
        return false;
    }

    dbus->bus_get_private = dlsym(library, "dbus_bus_get_private");
    dbus->set_exit_on_disconnect = dlsym(library, "dbus_connection_set_exit_on_disconnect");
    dbus->new_method_call = dlsym(library, "dbus_message_new_method_call");
    dbus->set_no_reply = dlsym(library, "dbus_message_set_no_reply");
    dbus->append_args = dlsym(library, "dbus_message_append_args");
    dbus->send = dlsym(library, "dbus_connection_send");
    dbus->flush = dlsym(library, "dbus_connection_flush");
    dbus->message_unref = dlsym(library, "dbus_message_unref");
    dbus->close = dlsym(library, "dbus_connection_close");
    dbus->connection_unref = dlsym(library, "dbus_connection_unref");

    return dbus->bus_get_private != NULL && dbus->set_exit_on_disconnect != NULL && dbus->new_method_call != NULL && dbus->set_no_reply != NULL &&
        dbus->append_args != NULL && dbus->send != NULL && dbus->flush != NULL && dbus->message_unref != NULL && dbus->close != NULL && dbus->connection_unref != NULL;
}

// Asks the desktop (GNOME, KDE and others) with D-Bus. The request lasts until its connection is closed, also if the program crashes
void Platform_keep_awake(bool awake)
{
    static DBus dbus;
    static void* connection = NULL;

    if (!awake && connection != NULL)
    {
        dbus.close(connection);
        dbus.connection_unref(connection);
        connection = NULL;
    }

    if (!awake || connection != NULL || !load_dbus(&dbus))
    {
        return;
    }

    connection = dbus.bus_get_private(DBUS_BUS_SESSION, NULL);
    if (connection == NULL)
    {
        return;
    }
    dbus.set_exit_on_disconnect(connection, false);

    void* message = dbus.new_method_call("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver", "org.freedesktop.ScreenSaver", "Inhibit");
    if (message == NULL)
    {
        return;
    }

    const char* name = "BadZX";
    const char* reason = "BadZX is running";
    dbus.set_no_reply(message, true);
    if (dbus.append_args(message, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &reason, DBUS_TYPE_INVALID))
    {
        dbus.send(connection, message, NULL);
        dbus.flush(connection);
    }
    dbus.message_unref(message);
}

#endif

void Platform_show_error(const char* message)
{
    fprintf(stderr, "BadZX: %s\n", message);

#ifdef __APPLE__
    // Nobody sees that output when the program is started from Finder
    CFStringRef text = create_cf_string(message);
    if (text != NULL)
    {
        CFOptionFlags response;
        CFUserNotificationDisplayAlert(0.0, kCFUserNotificationStopAlertLevel, NULL, NULL, NULL, CFSTR("BadZX"), text, NULL, NULL, NULL, &response);
        CFRelease(text);
    }
#endif
}

void Platform_attach_console(void)
{
}

bool Platform_can_set_refresh_rate(void)
{
    return false;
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
        const Embedded_Resource* resource = &Embedded_resources[i];
        if (resource->id == resource_id && strcmp(resource->type, type) == 0)
        {
            *size = resource->size;
            return resource->data;
        }
    }

    *size = 0;
    return NULL;
}
#pragma endregion
