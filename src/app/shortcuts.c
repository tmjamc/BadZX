#include "shortcuts.h"

#include <stdio.h>
#include <string.h>
#include "keyboard.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define SEPARATOR      " + "
#define MODIFIER_COUNT (sizeof(MODIFIERS) / sizeof(MODIFIERS[0]))
#define KEY_NAME_COUNT (sizeof(KEY_NAMES) / sizeof(KEY_NAMES[0]))

#ifdef __APPLE__
#define FULL_SCREEN_DEFAULT 0 // Control + Command + F is always in the menu of the system
#define CONTROL_NAME        "Control"
#define ALT_NAME            "Option"
#else
#define FULL_SCREEN_DEFAULT (SHORTCUTS_ALT | KEYBOARD_KEY_RETURN)
#define CONTROL_NAME        "Ctrl"
#define ALT_NAME            "Alt"
#endif

typedef struct
{
    const char* name;
    const char* setting;
    int default_shortcut;
} ActionInfo;

typedef struct
{
    int code;
    const char* name;
} KeyName;

static const ActionInfo ACTIONS[SHORTCUTS_ACTION_COUNT] =
{
    [SHORTCUTS_ACTION_OPEN_MEDIA]            = { "Open media", "openMedia", KEYBOARD_KEY_F3 },
    [SHORTCUTS_ACTION_SAVE_SNAPSHOT]         = { "Save snapshot", "saveSnapshot", KEYBOARD_KEY_F2 },
    [SHORTCUTS_ACTION_REWIND]                = { "Rewind (hold)", "rewind", KEYBOARD_KEY_F6 },
    [SHORTCUTS_ACTION_SCREENSHOT]            = { "Take screenshot", "screenshot", KEYBOARD_KEY_F10 },
    [SHORTCUTS_ACTION_RESET]                 = { "Reset", "reset", KEYBOARD_KEY_F5 },
    [SHORTCUTS_ACTION_NMI]                   = { "NMI button (DivMMC, Scorpion)", "nmi", KEYBOARD_KEY_F4 },
    [SHORTCUTS_ACTION_SELECT_MODEL]          = { "Select model", "selectModel", KEYBOARD_KEY_F9 },
    [SHORTCUTS_ACTION_PAUSE]                 = { "Pause / Resume", "pause", 0 },
    [SHORTCUTS_ACTION_FAST_FORWARD]          = { "Fast forward (hold)", "fastForward", KEYBOARD_KEY_F7 },
    [SHORTCUTS_ACTION_BASIC_KEYS]            = { "Symbols and commands", "symbolsAndCommands", KEYBOARD_KEY_TAB },
    [SHORTCUTS_ACTION_FULL_SCREEN]           = { "Full screen", "fullScreen", FULL_SCREEN_DEFAULT },
    [SHORTCUTS_ACTION_TAPE_MANAGER]          = { "Tape manager", "tapeManager", KEYBOARD_KEY_F8 },
    [SHORTCUTS_ACTION_DISK_MANAGER]          = { "Floppy disk manager", "diskManager", 0 },
    [SHORTCUTS_ACTION_SOUND_MANAGER]         = { "Sound manager", "soundManager", 0 },
    [SHORTCUTS_ACTION_RZX_MANAGER]           = { "RZX Recording manager", "rzxManager", 0 },
    [SHORTCUTS_ACTION_RZX_PLAY]              = { "RZX: play a recording", "rzxPlay", 0 },
    [SHORTCUTS_ACTION_RZX_PREVIOUS_BOOKMARK] = { "RZX: previous bookmark", "rzxPreviousBookmark", 0 },
    [SHORTCUTS_ACTION_RZX_PREVIOUS_FRAME]    = { "RZX: previous frame", "rzxPreviousFrame", 0 },
    [SHORTCUTS_ACTION_RZX_NEXT_FRAME]        = { "RZX: next frame", "rzxNextFrame", 0 },
    [SHORTCUTS_ACTION_RZX_NEXT_BOOKMARK]     = { "RZX: next bookmark", "rzxNextBookmark", 0 },
    [SHORTCUTS_ACTION_RZX_RECORD]            = { "RZX: record", "rzxRecord", 0 },
    [SHORTCUTS_ACTION_RZX_STOP]              = { "RZX: stop", "rzxStop", 0 },
    [SHORTCUTS_ACTION_RZX_UNDO]              = { "RZX: undo / redo", "rzxUndo", 0 },
    [SHORTCUTS_ACTION_RZX_BOOKMARK]          = { "RZX: insert a bookmark", "rzxBookmark", 0 },
    [SHORTCUTS_ACTION_RZX_FINISH]            = { "RZX: finish", "rzxFinish", 0 },
    [SHORTCUTS_ACTION_KEYBOARD]              = { "Keyboard", "keyboard", 0 },
    [SHORTCUTS_ACTION_POKES]                 = { "Pokes", "pokes", 0 },
    [SHORTCUTS_ACTION_DEBUGGER]              = { "Debugger", "debugger", KEYBOARD_KEY_F12 },
    [SHORTCUTS_ACTION_DEBUGGER_STEP_INTO]    = { "Debugger: step into", "debuggerStepInto", KEYBOARD_KEY_F7 },
    [SHORTCUTS_ACTION_DEBUGGER_STEP_OVER]    = { "Debugger: step over", "debuggerStepOver", KEYBOARD_KEY_F8 },
    [SHORTCUTS_ACTION_DEBUGGER_STEP_OUT]     = { "Debugger: step out", "debuggerStepOut", 0 },
    [SHORTCUTS_ACTION_DEBUGGER_STEP_BACK]    = { "Debugger: step back", "debuggerStepBack", KEYBOARD_KEY_F6 },
    [SHORTCUTS_ACTION_DEBUGGER_CONTINUE]     = { "Debugger: continue", "debuggerContinue", KEYBOARD_KEY_F9 },
    [SHORTCUTS_ACTION_DETACH_UI]             = { "Detach / Attach UI", "detachUi", 0 },
    [SHORTCUTS_ACTION_GIGASCREEN]            = { "GigaScreen", "gigascreen", 0 },
    [SHORTCUTS_ACTION_SETTINGS]              = { "Settings", "settings", 0 },
    [SHORTCUTS_ACTION_HELP]                  = { "Help", "help", KEYBOARD_KEY_F1 },
};

static const KeyName MODIFIERS[] =
{
    { SHORTCUTS_CONTROL, CONTROL_NAME }, { SHORTCUTS_SHIFT, "Shift" }, { SHORTCUTS_ALT, ALT_NAME },
};

// The letters and the digits are their own name
static const KeyName KEY_NAMES[] =
{
    { KEYBOARD_KEY_F1, "F1" }, { KEYBOARD_KEY_F2, "F2" }, { KEYBOARD_KEY_F3, "F3" }, { KEYBOARD_KEY_F4, "F4" }, { KEYBOARD_KEY_F5, "F5" }, { KEYBOARD_KEY_F6, "F6" },
    { KEYBOARD_KEY_F7, "F7" }, { KEYBOARD_KEY_F8, "F8" }, { KEYBOARD_KEY_F9, "F9" }, { KEYBOARD_KEY_F10, "F10" }, { KEYBOARD_KEY_F11, "F11" }, { KEYBOARD_KEY_F12, "F12" },
    { KEYBOARD_KEY_TAB, "Tab" }, { KEYBOARD_KEY_INSERT, "Insert" }, { KEYBOARD_KEY_DELETE, "Delete" }, { KEYBOARD_KEY_HOME, "Home" }, { KEYBOARD_KEY_END, "End" },
    { KEYBOARD_KEY_PAGE_UP, "Page Up" }, { KEYBOARD_KEY_PAGE_DOWN, "Page Down" },
    { KEYBOARD_KEY_LEFT, "Left" }, { KEYBOARD_KEY_RIGHT, "Right" }, { KEYBOARD_KEY_UP, "Up" }, { KEYBOARD_KEY_DOWN, "Down" },
    { KEYBOARD_KEY_RETURN, "Enter" }, { KEYBOARD_KEY_BACKSPACE, "Backspace" }, { KEYBOARD_KEY_ESCAPE, "Esc" },
};

static bool is_debugger_step(Shortcuts_Action action)
{
    return action >= SHORTCUTS_ACTION_DEBUGGER_STEP_INTO && action <= SHORTCUTS_ACTION_DEBUGGER_CONTINUE;
}

static Shortcuts_Action find_in_group(int pressed, bool debugger_steps)
{
    for (int i = 0; i < SHORTCUTS_ACTION_COUNT; i++)
    {
        if (Settings_current.shortcuts[i] == pressed && is_debugger_step(i) == debugger_steps)
        {
            return (Shortcuts_Action)i;
        }
    }

    return SHORTCUTS_ACTION_NONE;
}

static Shortcuts_Action find_exact(int pressed, bool debugging)
{
    const Shortcuts_Action step = debugging ? find_in_group(pressed, true) : SHORTCUTS_ACTION_NONE;
    return step != SHORTCUTS_ACTION_NONE ? step : find_in_group(pressed, false);
}

static bool is_letter_or_digit(int key)
{
    return (key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9');
}

const char* Shortcuts_get_name(Shortcuts_Action action)
{
    return ACTIONS[action].name;
}

const char* Shortcuts_get_setting(Shortcuts_Action action)
{
    return ACTIONS[action].setting;
}

int Shortcuts_get_default(Shortcuts_Action action)
{
    return ACTIONS[action].default_shortcut;
}

int Shortcuts_get_effective(Shortcuts_Action action, int shortcut)
{
    return action == SHORTCUTS_ACTION_PAUSE && shortcut == 0 ? KEYBOARD_KEY_ESCAPE : shortcut;
}

bool Shortcuts_can_share(Shortcuts_Action action, Shortcuts_Action other)
{
    return is_debugger_step(action) != is_debugger_step(other) && action != SHORTCUTS_ACTION_DEBUGGER && other != SHORTCUTS_ACTION_DEBUGGER;
}

Shortcuts_Action Shortcuts_find(int pressed, bool debugging)
{
    const Shortcuts_Action action = find_exact(pressed, debugging);
    if (action != SHORTCUTS_ACTION_NONE)
    {
        return action;
    }

    // Shift and Ctrl are also keys of the Spectrum: fast forward has to work while a game uses them. Tab with Ctrl or Alt is for the system
    const int key = pressed & SHORTCUTS_KEY_MASK;
    if (key == KEYBOARD_KEY_TAB && (pressed & (SHORTCUTS_CONTROL | SHORTCUTS_ALT)))
    {
        return SHORTCUTS_ACTION_NONE;
    }

    return find_exact(key, debugging);
}

bool Shortcuts_is_valid(int shortcut)
{
    const int key = shortcut & SHORTCUTS_KEY_MASK;
    const bool alt = (shortcut & SHORTCUTS_ALT) != 0;

    if (key >= KEYBOARD_KEY_F1 && key <= KEYBOARD_KEY_F12)
    {
        return key != KEYBOARD_KEY_F4 || !alt; // Alt + F4 closes the window
    }

    switch (key)
    {
        case KEYBOARD_KEY_TAB:
            return !alt; // Alt + Tab changes the window

        case KEYBOARD_KEY_INSERT:
        case KEYBOARD_KEY_DELETE:
        case KEYBOARD_KEY_HOME:
        case KEYBOARD_KEY_END:
        case KEYBOARD_KEY_PAGE_UP:
        case KEYBOARD_KEY_PAGE_DOWN:
            return true;

        // The Spectrum has these, and Shift and Ctrl. Ctrl + Alt is AltGr
        case KEYBOARD_KEY_LEFT:
        case KEYBOARD_KEY_RIGHT:
        case KEYBOARD_KEY_UP:
        case KEYBOARD_KEY_DOWN:
        case KEYBOARD_KEY_RETURN:
        case KEYBOARD_KEY_BACKSPACE:
            return alt && (shortcut & SHORTCUTS_CONTROL) == 0;

        default:
            return is_letter_or_digit(key) && alt && (shortcut & SHORTCUTS_CONTROL) == 0;
    }
}

void Shortcuts_get_text(int shortcut, char* text, size_t size)
{
    text[0] = '\0';
    if (shortcut == 0)
    {
        return;
    }

    size_t length = 0;
    for (size_t i = 0; i < MODIFIER_COUNT; i++)
    {
        if (shortcut & MODIFIERS[i].code && length < size)
        {
            length += (size_t)snprintf(text + length, size - length, "%s" SEPARATOR, MODIFIERS[i].name);
        }
    }

    const int key = shortcut & SHORTCUTS_KEY_MASK;
    const char letter[2] = { (char)key, '\0' };
    const char* name = letter;
    for (size_t i = 0; i < KEY_NAME_COUNT; i++)
    {
        if (KEY_NAMES[i].code == key)
        {
            name = KEY_NAMES[i].name;
        }
    }

    if (length < size)
    {
        snprintf(text + length, size - length, "%s", name);
    }
}

int Shortcuts_parse(const char* text)
{
    if (text[0] == '\0')
    {
        return 0;
    }

    int shortcut = 0;
    for (size_t i = 0; i < MODIFIER_COUNT; i++)
    {
        const size_t length = strlen(MODIFIERS[i].name);
        if (strncmp(text, MODIFIERS[i].name, length) == 0 && strncmp(text + length, SEPARATOR, strlen(SEPARATOR)) == 0)
        {
            shortcut |= MODIFIERS[i].code;
            text += length + strlen(SEPARATOR);
        }
    }

    if (is_letter_or_digit(text[0]) && text[1] == '\0')
    {
        shortcut |= text[0];
    }

    for (size_t i = 0; i < KEY_NAME_COUNT; i++)
    {
        if (strcmp(KEY_NAMES[i].name, text) == 0)
        {
            shortcut |= KEY_NAMES[i].code;
        }
    }

    return Shortcuts_is_valid(shortcut) ? shortcut : -1;
}
