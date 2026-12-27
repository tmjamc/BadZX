#ifndef WINDOW_WINDOWS_H
#define WINDOW_WINDOWS_H

#include <stdbool.h>
#include <GLFW/glfw3.h>

// Only on Windows
void Window_windows_silence_alt_enter(GLFWwindow* window);

// If a minimized window goes back to maximized when it's restored
bool Window_windows_restores_maximized(GLFWwindow* window);

#endif
