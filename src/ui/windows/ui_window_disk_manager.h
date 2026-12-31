#ifndef UI_WINDOW_DISK_MANAGER_H
#define UI_WINDOW_DISK_MANAGER_H

#include "ui_window.h"

extern UI_Window UI_window_disk_manager;
extern int UI_window_disk_manager_drive;

void UI_window_disk_manager_open(void);
void UI_window_disk_manager_beta_insert(int drive, const char* file_name);
void UI_window_disk_manager_p3dos_insert(int drive, const char* file_name);

#endif
