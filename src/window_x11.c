#include "window_x11.h"

#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>

// Apart from win_app.c because the names of Xlib clash with its own ones

#define DO_NOT_BYPASS 2 // Value of _NET_WM_BYPASS_COMPOSITOR

// GLFW asks the desktop to let a window in full screen draw straight to the screen, which shows tearing with some drivers although the
// frames wait for the monitor. Called after each glfwSetWindowMonitor that enters full screen
void Window_x11_keep_compositor(GLFWwindow* window)
{
    Display* display = glfwGetX11Display();
    const unsigned long value = DO_NOT_BYPASS;

    XChangeProperty(display, glfwGetX11Window(window), XInternAtom(display, "_NET_WM_BYPASS_COMPOSITOR", False), XA_CARDINAL, 32,
        PropModeReplace, (const unsigned char*)&value, 1);
    XFlush(display);
}
