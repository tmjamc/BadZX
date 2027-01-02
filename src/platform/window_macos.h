#ifndef WINDOW_MACOS_H
#define WINDOW_MACOS_H

#include <GLFW/glfw3.h>

// Only on macOS

// These are only for the main thread

// Call it before glfwInit. The action receives the file of "Open with", a double click or the icon of the dock: macOS sends it to the BadZX that
// is already open or, when it starts, during glfwInit
void Window_macos_set_open_file_action(void (*action)(const char* path));

// The menu has an "Enter Full Screen" item (Control + Command + F) for the full screen of the system. It calls this function instead
void Window_macos_set_full_screen_action(void (*action)(void));

// The green button of the window maximizes it, instead of entering the full screen of the system. GLFW undoes it when the window leaves its
// own full screen
void Window_macos_disable_full_screen_button(GLFWwindow* window);

// GLFW keeps a full screen window over the ones of every program. This lets the others be seen when they are active, as the browser with the
// manual
void Window_macos_share_full_screen(GLFWwindow* window);

// Shows or hides the pointer, as the mode of the window says. GLFW doesn't do it when the mode changes with the pointer already outside the window
// or without the focus, and it stays hidden
void Window_macos_update_pointer(GLFWwindow* window);

// When a window changes its size, the main thread updates its OpenGL context, and it crashes if the emulation thread is drawing with it.
// Once protected, the update waits until the context is unlocked
void Window_macos_protect_context(GLFWwindow* window);

// For the thread that draws
void Window_macos_lock_context(GLFWwindow* window);
void Window_macos_unlock_context(GLFWwindow* window);

#endif
