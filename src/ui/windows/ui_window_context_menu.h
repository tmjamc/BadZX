#ifndef UI_WINDOW_CONTEXT_MENU_H
#define UI_WINDOW_CONTEXT_MENU_H

#include "ui_window.h"

extern UI_Window UI_window_context_menu;

void UI_window_context_menu_open(void);
void UI_window_context_menu_close(void); // With its submenu. Nothing if it isn't open

#endif
