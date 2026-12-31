#ifndef WINDOW_WINDOWS_H
#define WINDOW_WINDOWS_H

#include <stdbool.h>
#include <GLFW/glfw3.h>

// Only on Windows
void Window_windows_limit_menu(GLFWwindow* window);

// Windows asks before shutting down while unsaved returns true. After Window_windows_limit_menu, with the same window
void Window_windows_ask_before_shutdown(GLFWwindow* window, bool (*unsaved)(void));

// If a minimized window goes back to maximized when it's restored
bool Window_windows_restores_maximized(GLFWwindow* window);

#endif
