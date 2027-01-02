#ifndef UI_WINDOW_OPEN_FILE_H
#define UI_WINDOW_OPEN_FILE_H

#include <stdint.h>
#include "ui_window.h"
#include "ui_edit.h"
#include "models.h"
#include "file_type.h"

typedef enum
{
    UI_OPEN_FILE_MODE_OPEN,
    UI_OPEN_FILE_MODE_SAVE
} UI_OpenFileMode;

extern int UI_window_open_file_selected_model; // For the auto load of a tape or a Beta disk, see Model_choice_count
extern char UI_window_open_file_name[UI_EDIT_MAX_LENGTH + 1];
extern UI_Window UI_window_open_file;

// The filter has the types of the files that it shows (FILE_TYPE_*).
// Not over another modal window, except to open a ROM, from the window that edits a model, or a .pok, from the one of the pokes
void UI_window_open_file_open(UI_OpenFileMode file_mode, uint16_t filter, void(*callback)(const char*));
void UI_window_open_file_clean_up(void);
// After opening it to save: another title, and a name that isn't kept for the next time
void UI_window_open_file_suggest_name(const char* title, const char* name);
// Called by the callback to keep the dialog open, e.g. while it asks whether to replace the file
// Calls the callback with the only file of a zip, without the dialog. If it has several, opens the dialog to choose one
void UI_window_open_file_open_zip(const char* path, uint16_t filter, void(*callback)(const char*));

void UI_window_open_file_keep_open(void);

#endif
