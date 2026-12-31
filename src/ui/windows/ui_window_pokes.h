#ifndef UI_WINDOW_POKES_H
#define UI_WINDOW_POKES_H

#include "ui_window.h"

extern UI_Window UI_window_pokes;

// Shows the trainers of Pokes_trainers, if there are any. If it's already open, it shows the ones of the new file. It can open over the
// open dialog, which closes then
void UI_window_pokes_open(void);

#endif
