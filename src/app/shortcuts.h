#ifndef SHORTCUTS_H
#define SHORTCUTS_H

#include <stdbool.h>
#include <stddef.h>

// The keys of the emulator, not the ones of the Spectrum. A shortcut is the code of a key (keyboard.h) with its modifiers, or 0 for none

#define SHORTCUTS_KEY_MASK  0x00ff
#define SHORTCUTS_SHIFT     0x0100
#define SHORTCUTS_CONTROL   0x0200
#define SHORTCUTS_ALT       0x0400

#define SHORTCUTS_TEXT_SIZE 48

// The order of the list in the settings window. A new one also needs its line in shortcuts.c and in UI_action_run
typedef enum
{
    SHORTCUTS_ACTION_NONE = -1,
    SHORTCUTS_ACTION_OPEN_MEDIA,
    SHORTCUTS_ACTION_SAVE_SNAPSHOT,
    SHORTCUTS_ACTION_REWIND, // Also while it's held
    SHORTCUTS_ACTION_SCREENSHOT,
    SHORTCUTS_ACTION_RESET,
    SHORTCUTS_ACTION_NMI,
    SHORTCUTS_ACTION_SELECT_MODEL,
    SHORTCUTS_ACTION_PAUSE,
    SHORTCUTS_ACTION_FAST_FORWARD, // While it's held
    SHORTCUTS_ACTION_BASIC_KEYS,
    SHORTCUTS_ACTION_FULL_SCREEN,
    SHORTCUTS_ACTION_TAPE_MANAGER,
    SHORTCUTS_ACTION_DISK_MANAGER,
    SHORTCUTS_ACTION_SOUND_MANAGER,
    SHORTCUTS_ACTION_RZX_MANAGER,
    SHORTCUTS_ACTION_RZX_PLAY, // From here to RZX_FINISH, the buttons of the RZX manager
    SHORTCUTS_ACTION_RZX_PREVIOUS_BOOKMARK,
    SHORTCUTS_ACTION_RZX_PREVIOUS_FRAME,
    SHORTCUTS_ACTION_RZX_NEXT_FRAME,
    SHORTCUTS_ACTION_RZX_NEXT_BOOKMARK,
    SHORTCUTS_ACTION_RZX_RECORD,
    SHORTCUTS_ACTION_RZX_STOP,
    SHORTCUTS_ACTION_RZX_UNDO,
    SHORTCUTS_ACTION_RZX_BOOKMARK,
    SHORTCUTS_ACTION_RZX_FINISH,
    SHORTCUTS_ACTION_KEYBOARD,
    SHORTCUTS_ACTION_POKES,
    SHORTCUTS_ACTION_DEBUGGER,
    SHORTCUTS_ACTION_DEBUGGER_STEP_INTO, // From here to DEBUGGER_CONTINUE, only while the debugger is stopped
    SHORTCUTS_ACTION_DEBUGGER_STEP_OVER,
    SHORTCUTS_ACTION_DEBUGGER_STEP_OUT,
    SHORTCUTS_ACTION_DEBUGGER_STEP_BACK,
    SHORTCUTS_ACTION_DEBUGGER_CONTINUE,
    SHORTCUTS_ACTION_DETACH_UI,
    SHORTCUTS_ACTION_GIGASCREEN,
    SHORTCUTS_ACTION_SETTINGS,
    SHORTCUTS_ACTION_HELP,
    SHORTCUTS_ACTION_COUNT
} Shortcuts_Action;

const char* Shortcuts_get_name(Shortcuts_Action action);
const char* Shortcuts_get_setting(Shortcuts_Action action); // Its key in the settings file
int Shortcuts_get_default(Shortcuts_Action action);

// What works with that shortcut in the settings: without one, Esc pauses and resumes. It can't be given to an action, as the windows use it
int Shortcuts_get_effective(Shortcuts_Action action, int shortcut);

// The steps of the debugger can have the same shortcut as the actions that work while it isn't stopped
bool Shortcuts_can_share(Shortcuts_Action action, Shortcuts_Action other);

// The action of some pressed keys, with the shortcuts of the settings. While the debugger is stopped, its steps go first
Shortcuts_Action Shortcuts_find(int pressed, bool debugging);

// The Spectrum and the windows need some keys. The system, others
bool Shortcuts_is_valid(int shortcut);

void Shortcuts_get_text(int shortcut, char* text, size_t size); // Empty for none
int Shortcuts_parse(const char* text); // 0 for an empty text, -1 if it isn't a valid shortcut

#endif
