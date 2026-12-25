#ifndef UI_ACTIONS_H
#define UI_ACTIONS_H

void UI_action_open_media(void);
void UI_action_save_media(void);
void UI_action_pause_resume(void);
void UI_action_reset(void);
void UI_action_select_model(void);
void UI_action_record_rzx(void);
void UI_action_save_rzx(void); // The recording that could not be written, with another name
void UI_action_stop_rzx(void); // The playback or the recording
void UI_action_tape_manager(void);
void UI_action_disk_manager(void);
void UI_action_sound_manager(void);
void UI_action_rzx_manager(void);
void UI_action_keyboard(void);
void UI_action_toggle_full_screen(void);
void UI_action_toggle_detach_ui(void);
void UI_action_change_giga_screen(void);
void UI_action_display_settings(void);
void UI_action_joystick_settings(void);
void UI_action_quit(void);

#endif
