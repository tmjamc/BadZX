#ifndef UI_ACTIONS_H
#define UI_ACTIONS_H

#include "models.h"
#include "shortcuts.h"

// Why a recording can't go on after a change (reason of UI_action_ask_recording)
#define UI_RECORDING_ENDS_INVES  "The Inves Spectrum+ can't be recorded."
#define UI_RECORDING_ENDS_CUSTOM "The custom models can't be recorded."
#define UI_RECORDING_ENDS_DIVMMC "The Spectrum can't be recorded with the DivMMC."

// The one of a model, NULL if it can be recorded
const char* UI_action_recording_end_reason(const Model_Info* model);
const char* UI_action_choice_recording_end_reason(int choice); // Of a model that the user can choose (Model_choice_count)

// Calls action, which resets the machine or loads something in it. While recording it asks first whether to go on recording, to stop
// (the recording is saved) or to cancel the action. end_reason tells why the recording can't go on, NULL if it can.
void UI_action_ask_recording(const char* title, const char* end_reason, void(*action)(void));

// Tells why a custom model could not be started (Model_rom_error)
void UI_action_show_rom_error(void);

// The same for a file that isn't in use yet. The first line says what can't be done
void UI_action_show_rom_file_error(const char* first_line, Model_RomResult result, const char* path);

// Resets the machine with another model. Returns false if it can't be started, after telling why
bool UI_action_change_model(int choice);

void UI_action_run(Shortcuts_Action action);
void UI_action_close_context(void); // Before an action that the context menu can call

void UI_action_open_media(void);
void UI_action_open_file(const char* path); // As if it was chosen in the window of UI_action_open_media, with the current model
void UI_action_save_media(void);
void UI_action_rewind(void);
void UI_action_screenshot(void);
void UI_action_pokes(void);
void UI_action_open_pokes(void); // Also over the window of the pokes
void UI_action_pause_resume(void);
void UI_action_reset(void);
void UI_action_nmi(void);
void UI_action_update_magic_button(void);
void UI_action_show_divmmc_error(void); // Of the last DivMMC_load
const char* UI_action_get_card_name(const char* path); // Of an image, a folder or a drive
void UI_action_show_card_read_only(void); // If the card should be written and can't
void UI_action_set_card_read_only(bool read_only); // When it can be written again, the Spectrum is reset
void UI_action_restart_divmmc(void); // After a change of its settings
void UI_action_select_model(void);
void UI_action_record_rzx(void);
void UI_action_save_rzx(void); // The recording that could not be written, with another name
void UI_action_finish_rzx(void); // A small copy of the one that plays
void UI_action_stop_rzx(void); // The playback or the recording
void UI_action_new_tape(void); // Creates an empty .tap file and inserts it
void UI_action_new_beta_disk(int drive); // Asks for the name, creates the file of an empty disk and inserts it, after asking about the changes of the one in the drive
void UI_action_new_p3dos_disk(int drive);
void UI_action_save_beta_disk(int drive); // To its file, or asking for one if it has none that can be written
void UI_action_save_p3dos_disk(int drive);

// Calls action, which takes a disk out of its drive. If the disk has changes it asks first whether to save them, to lose them or to cancel the action
void UI_action_ask_beta_disk_changes(const char* title, int drive, void(*action)(void));
void UI_action_ask_p3dos_disk_changes(const char* title, int drive, void(*action)(void));

void UI_action_tape_manager(void);
void UI_action_disk_manager(void);
void UI_action_sound_manager(void);
void UI_action_rzx_manager(void);
void UI_action_debugger(void);
void UI_action_memory_search(void);
void UI_action_card_manager(void);
void UI_action_printer(void);
void UI_action_save_pokes(void); // The values of the memory search, as a .pok file
void UI_action_keyboard(void);
void UI_action_basic_keys(void); // Opens or closes its window
void UI_action_toggle_full_screen(void);
void UI_action_toggle_detach_ui(void);
void UI_action_change_giga_screen(void);
void UI_action_settings(void);
void UI_action_help(void); // Opens the manual in the browser
void UI_action_about(void);
void UI_action_save_failed(void); // The file of a job could not be saved: if BadZX was about to exit, it stays open
void UI_action_quit(void); // Asks first about what is being saved to tape and the modified disks

// Once per frame: asks what to do with the inserted tape when the Spectrum starts saving, and writes what it has saved
void UI_action_update_tape_saving(void);

// Once per frame: goes on after saving a disk of the question, and asks before closing when the user closes the window
void UI_action_update_disks(void);

#endif
