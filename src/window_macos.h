#ifndef WINDOW_MACOS_H
#define WINDOW_MACOS_H

#include <GLFW/glfw3.h>

// Only on macOS

// These are only for the main thread

// The menu has an "Enter Full Screen" item (Control + Command + F) for the full screen of the system. It calls this function instead
void Window_macos_set_full_screen_action(void (*action)(void));

// The green button of the window maximizes it, instead of entering the full screen of the system. GLFW undoes it when the window leaves its
// own full screen
void Window_macos_disable_full_screen_button(GLFWwindow* window);

// When a window changes its size, the main thread updates its OpenGL context, and it crashes if the emulation thread is drawing with it.
// Once protected, the update waits until the context is unlocked
void Window_macos_protect_context(GLFWwindow* window);

// For the thread that draws
void Window_macos_lock_context(GLFWwindow* window);
void Window_macos_unlock_context(GLFWwindow* window);

#endif
