#ifndef UI_WINDOW_OPEN_FILE_H
#define UI_WINDOW_OPEN_FILE_H

#include <stdint.h>
#include "ui_window.h"
#include "ui_edit.h"
#include "models.h"

#define UI_FILE_FILTER_TAPE         0x0001
#define UI_FILE_FILTER_FLOPPY_BETA  0x0002
#define UI_FILE_FILTER_FLOPPY_P3DOS 0x0004
#define UI_FILE_FILTER_SNAPSHOT_Z80 0x0008
#define UI_FILE_FILTER_SNAPSHOT_SNA 0x0010
#define UI_FILE_FILTER_SNAPSHOT_SZX 0x0020
#define UI_FILE_FILTER_SNAPSHOT_SP  0x0040
#define UI_FILE_FILTER_SNAPSHOT_SEM 0x0080
#define UI_FILE_FILTER_RZX          0x0100
#define UI_FILE_FILTER_ROM          0x0200
#define UI_FILE_FILTER_TAP          0x0400 // The only tapes that can be created
#define UI_FILE_FILTER_TRD          0x0800 // The only Beta disks that can be saved
#define UI_FILE_FILTER_POKES        0x1000

typedef enum
{
    UI_OPEN_FILE_MODE_OPEN,
    UI_OPEN_FILE_MODE_SAVE
} UI_OpenFileMode;

extern int UI_window_open_file_selected_model; // For the auto load of a tape, see Model_choice_count
extern char UI_window_open_file_name[UI_EDIT_MAX_LENGTH + 1];
extern UI_Window UI_window_open_file;

// Not over another modal window, except to open a ROM, from the window that edits a model, or a .pok, from the one of the pokes
void UI_window_open_file_open(UI_OpenFileMode file_mode, uint16_t filter, void(*callback)(const char*));
void UI_window_open_file_clean_up(void);
// After opening it to save: another title, and a name that isn't kept for the next time
void UI_window_open_file_suggest_name(const char* title, const char* name);
// Called by the callback to keep the dialog open, e.g. while it asks whether to replace the file
void UI_window_open_file_keep_open(void);

#endif
