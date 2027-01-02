#ifndef APP_INTERNAL_H
#define APP_INTERNAL_H

// Shared by app.c (the windows, the requests, the start and the end) and app_input.c (the keyboard and the mouse)

#include "app.h"

// What the other threads ask the main thread, the only one that can use the windows
#define REQUEST_CLOSE       0x01
#define REQUEST_FULL_SCREEN 0x02
#define REQUEST_UI_DETACH   0x04
#define REQUEST_COPY        0x08
#define REQUEST_PASTE       0x10
#define REQUEST_RATE        0x20
#define REQUEST_UI_SCALE    0x40
#define REQUEST_UI_CLOSE    0x80
#define REQUEST_ASK_CLOSE   0x100
#define REQUEST_MOUSE       0x200

// Any thread
void App_add_request(long request);

// Only the main thread
void App_set_input_callbacks(GLFWwindow* window);
void App_update_mouse_capture(void); // As App_capture_mouse asked
float App_get_pixels_per_unit(GLFWwindow* window);

#endif
