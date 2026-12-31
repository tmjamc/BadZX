#ifndef WINDOW_WINDOWS_H
#define WINDOW_WINDOWS_H

#include <stdbool.h>
#include <GLFW/glfw3.h>

// Only on Windows
void Window_windows_limit_menu(GLFWwindow* window);

// Windows asks before shutting down while unsaved returns true, and calls on_shutdown when it's going to do it: the program can be ended
// as soon as on_shutdown returns. After Window_windows_limit_menu, with the same window
void Window_windows_set_shutdown_actions(GLFWwindow* window, bool (*unsaved)(void), void (*on_shutdown)(void));

// If a minimized window goes back to maximized when it's restored
bool Window_windows_restores_maximized(GLFWwindow* window);

#endif
