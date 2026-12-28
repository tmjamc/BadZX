#ifndef SCREENSHOT_H
#define SCREENSHOT_H

// The picture of the Spectrum as the window shows it, with its filter, but without the UI or the black bars around it. It's saved as a .png
// in the folder BadZX of the pictures of the user, and a notification tells its name

void Screenshot_take(void); // Of the next frame that is drawn
void Screenshot_frame(void); // After drawing each frame, before the UI

#endif
