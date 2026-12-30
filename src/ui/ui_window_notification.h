#ifndef UI_WINDOW_NOTIFICATION_H
#define UI_WINDOW_NOTIFICATION_H

#include "ui_window.h"

typedef enum
{
    UI_NOTIFICATION_TYPE_TAPE,
    UI_NOTIFICATION_TYPE_FLOPPY_BETA,
    UI_NOTIFICATION_TYPE_FLOPPY_PLUS3,
    UI_NOTIFICATION_TYPE_RECORDING, // Stays while an RZX is recorded, and comes back after the others
    UI_NOTIFICATION_TYPE_PAUSED, // Goes away when the emulation is resumed
    UI_NOTIFICATION_TYPE_MESSAGE
} UI_NotificationType;

extern UI_Window UI_window_notification;

void UI_window_notification_open(void);
void UI_window_notification_notify(UI_NotificationType type, const char* message);

#endif
