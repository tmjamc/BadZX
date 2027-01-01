#ifndef SCREENSHOT_H
#define SCREENSHOT_H

#include <stdbool.h>
#include <stdint.h>

// Takes the picture of the next frame that is drawn, and opens the window that asks how to save it (ui_window_screenshot.c). It's saved as a .png in the
// folder BadZX of the pictures of the user, and a notification tells its name. Two pictures are taken:
// - Shown: as in the window, with its size and its filter, but without the UI or the black bars around it
// - Raw: the pixels of the ULA, with or without the border, and with or without the mix of GigaScreen

extern int Screenshot_shown_width; // Of the picture taken
extern int Screenshot_shown_height;
extern bool Screenshot_has_gigascreen; // GigaScreen mixed the picture taken

void Screenshot_take(void);
void Screenshot_frame(void); // After drawing each frame, before the UI
void Screenshot_get_raw_size(bool border, int* width, int* height);
void Screenshot_save(bool raw, bool border, bool disable_gigascreen); // Of the picture taken, once. The last two are only for the raw one
void Screenshot_discard(void);
// Saves another picture in the same way, in the background. The pixels go from the bottom row to the top one, and they are freed. The title starts
// the name of the file, and what names it in the notification: both are kept as pointers. When the file is written, and only then, the version is
// stored in saved_version, which can be NULL
void Screenshot_save_picture(uint8_t* pixels, int width, int height, int channels, const char* title, const char* what, uint32_t version, uint32_t* saved_version);

#endif
