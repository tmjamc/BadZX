// Prototype of the window code with GLFW (step 8.6 of the roadmap): ways of showing the frames, a second window and full screen.
// See README.md

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glad/gl.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "compiler.h"
#include "platform.h"
#include "screen_reader.h"

#define WINDOW_WIDTH         1056 // 352 x 288, three times
#define WINDOW_HEIGHT        864
#define UI_WIDTH             480
#define UI_HEIGHT            320
#define FRAMES_PER_SECOND    50
#define FRAME_TICKS          (PLATFORM_TICKS_PER_SECOND / FRAMES_PER_SECOND)
#define SPIN_TICKS           (PLATFORM_TICKS_PER_MILLISECOND * 2)
#define BAR_STEP             8    // Pixels that the bars move in each frame
#define BAR_DISTANCE         176
#define BAR_WIDTH            24
#define FRAME_NUMBERS        65536
#define RATE_FIRST_FRAME     50   // The first ones may be irregular
#define SETTLE_MILLISECONDS  1000
#define MEASURE_MILLISECONDS 4000
#define EVENTS_SECONDS       0.01
#define POINTER_SIZE         48

typedef enum
{
    PRESENT_SINGLE,     // Without a second buffer and glFlush, as BadZX does now
    PRESENT_SWAP,       // Swapping the buffers when the frame is ready
    PRESENT_SWAP_VSYNC, // Swapping them in step with the monitor, which sets the speed
    PRESENT_SWAP_WAIT,  // The same, waiting until the driver has no frames queued
    PRESENT_COUNT
} Present;

typedef enum
{
    SCREEN_WINDOW,
    SCREEN_BORDERLESS, // A window without frame that fills the monitor, as BadZX does now
    SCREEN_FULL,       // The full screen of GLFW, without changing the mode of the monitor
    SCREEN_COUNT
} Screen;

static const char* const present_names[PRESENT_COUNT] = { "single buffer", "swap", "swap + vsync", "vsync, no queue" };
static const char* const screen_names[SCREEN_COUNT] = { "window", "borderless", "full screen" };

static GLFWwindow* window = NULL;
static GLFWwindow* ui_window = NULL;
static Present present = PRESENT_SINGLE;
static Screen screen = SCREEN_WINDOW;
static int monitor_index = 0;
static bool ui_visible = false;

// Set by the main thread
static Platform_Thread* thread = NULL;
static Platform_Atomic running;
static Platform_Atomic viewport; // Width and height, 16 bits each
static Platform_Atomic ui_shown;
static Platform_Atomic pointer;  // Position of the mouse in the window, 16 bits each

// Written by the render thread. A measure reads them when the frames that it needs are finished
static int64_t start_ticks[FRAME_NUMBERS];
static Platform_Atomic render_microseconds; // The longest frame since it was read
static Platform_Atomic render_total;        // Microseconds of all the frames since it was set to 0
static Platform_Atomic frames_rendered;

static Present requested_present = PRESENT_SINGLE;
static Screen requested_screen = SCREEN_WINDOW;
static int requested_monitor = 0;

static void on_error(int code, const char* description)
{
    printf("GLFW error 0x%x: %s\n", code, description);
}

#pragma region Drawing
static void fill(int x, int y, int width, int height, float red, float green, float blue)
{
    glScissor(x, y, width, height);
    glClearColor(red, green, blue, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void draw_mark(int y, uint16_t frame)
{
    for (int i = 0; i < MARK_CELLS; i++)
    {
        const bool edge = i == 0 || i == MARK_CELLS - 1;
        const float bit = !edge && (frame >> (MARK_BIT_COUNT - i) & 1) ? 1.0f : 0.0f;

        fill(i * MARK_CELL_SIZE, y, MARK_CELL_SIZE, MARK_CELL_SIZE, edge ? 1.0f : bit, edge ? 0.0f : bit, edge ? 1.0f : bit);
    }
}

// A mark is drawn first and the other last: if they are different on the monitor, it showed an unfinished frame
static void draw_frame(int width, int height, uint32_t frame)
{
    glViewport(0, 0, width, height);
    glEnable(GL_SCISSOR_TEST);

    fill(0, 0, width, height, 0.1f, 0.1f, 0.2f);
    draw_mark(height - MARK_CELL_SIZE, (uint16_t)frame);

    for (int x = (int)(frame * BAR_STEP % BAR_DISTANCE) - BAR_DISTANCE; x < width; x += BAR_DISTANCE)
    {
        fill(x, 2 * MARK_CELL_SIZE, BAR_WIDTH, height - 4 * MARK_CELL_SIZE, 0.9f, 0.9f, 0.9f);
    }

    // Follows the mouse: its distance to the pointer of Windows shows the delay
    const long position = Platform_atomic_load(&pointer);
    fill((position >> 16) - POINTER_SIZE / 2, height - (position & 0xffff) - POINTER_SIZE / 2, POINTER_SIZE, POINTER_SIZE, 1.0f, 0.6f, 0.0f);

    draw_mark(0, (uint16_t)frame);
    glDisable(GL_SCISSOR_TEST);
}

static void show(GLFWwindow* target)
{
    if (present == PRESENT_SINGLE)
    {
        glFlush();
    }
    else
    {
        glfwSwapBuffers(target);
    }

    if (present == PRESENT_SWAP_WAIT && target == window)
    {
        glFinish();
    }
}

// The UI is drawn by the main context in a texture, which the context of its window copies: the contexts share textures, but not the
// VAOs and framebuffers that the UI uses
static void draw_ui(GLuint framebuffer, GLuint ui_framebuffer, uint32_t frame)
{
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    draw_frame(UI_WIDTH, UI_HEIGHT, frame);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glFlush(); // The other context sees the texture finished

    int width;
    int height;
    glfwGetFramebufferSize(ui_window, &width, &height);

    glfwMakeContextCurrent(ui_window);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, ui_framebuffer);
    glBlitFramebuffer(0, 0, UI_WIDTH, UI_HEIGHT, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    show(ui_window);
    glfwMakeContextCurrent(window);
}

static GLuint create_framebuffer(GLuint texture)
{
    GLuint framebuffer;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        printf("Error: incomplete framebuffer\n");
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return framebuffer;
}
#pragma endregion

#pragma region Render thread
static void wait_until(int64_t tick)
{
    while (Platform_get_ticks() < tick)
    {
        if (tick - Platform_get_ticks() > SPIN_TICKS)
        {
            Platform_wait_briefly();
        }
        else
        {
            Platform_pause_cpu();
        }
    }
}

static void render_run(void* data)
{
    (void)data;

    glfwMakeContextCurrent(ui_window);
    glfwSwapInterval(0); // Only one window can wait for the monitor

    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, UI_WIDTH, UI_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFlush();
    const GLuint ui_framebuffer = create_framebuffer(texture);

    glfwMakeContextCurrent(window);
    glfwSwapInterval(present >= PRESENT_SWAP_VSYNC ? 1 : 0);
    const GLuint framebuffer = create_framebuffer(texture);

    uint32_t frame = 0;
    int64_t rate_tick = 0;
    int64_t next_tick = Platform_get_ticks();

    while (Platform_atomic_load(&running))
    {
        const int64_t start_tick = Platform_get_ticks();
        if (frame == RATE_FIRST_FRAME)
        {
            rate_tick = start_tick;
        }

        start_ticks[frame % FRAME_NUMBERS] = start_tick;

        const long size = Platform_atomic_load(&viewport);
        draw_frame(size >> 16, size & 0xffff, frame);

        if (Platform_atomic_load(&ui_shown))
        {
            draw_ui(framebuffer, ui_framebuffer, frame);
        }

        const long microseconds = (long)((Platform_get_ticks() - start_tick) * 1000 / PLATFORM_TICKS_PER_MILLISECOND);
        if (microseconds > Platform_atomic_load(&render_microseconds))
        {
            Platform_atomic_store(&render_microseconds, microseconds);
        }

        Platform_atomic_store(&render_total, Platform_atomic_load(&render_total) + microseconds);

        show(window);

        frame++;
        Platform_atomic_store(&frames_rendered, (long)frame);

        if (present < PRESENT_SWAP_VSYNC)
        {
            next_tick += FRAME_TICKS;
            if (next_tick < Platform_get_ticks())
            {
                next_tick = Platform_get_ticks(); // Late: go on from now
            }

            wait_until(next_tick);
        }
    }

    if (frame > RATE_FIRST_FRAME)
    {
        const double seconds = (double)(Platform_get_ticks() - rate_tick) / (double)PLATFORM_TICKS_PER_SECOND;
        printf("%s, %s: %.3f frames/s\n", present_names[present], screen_names[screen], (frame - RATE_FIRST_FRAME) / seconds);
    }

    const GLenum error = glGetError();
    if (error != GL_NO_ERROR)
    {
        printf("OpenGL error 0x%x\n", error);
    }

    glfwMakeContextCurrent(NULL);
}
#pragma endregion

#pragma region Windows
static GLFWmonitor* get_monitor(void)
{
    int count;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    return count > 0 ? monitors[monitor_index % count] : NULL;
}

static void set_screen(Screen new_screen)
{
    screen = new_screen;

    GLFWmonitor* monitor = get_monitor();
    const GLFWvidmode* mode = glfwGetVideoMode(monitor);
    int x;
    int y;
    glfwGetMonitorPos(monitor, &x, &y);

    // The size of the mode is in screen coordinates, as the one of the window
    switch (screen)
    {
        case SCREEN_FULL:
            glfwSetWindowMonitor(window, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
            break;

        case SCREEN_BORDERLESS:
            glfwSetWindowMonitor(window, NULL, x, y, mode->width, mode->height, GLFW_DONT_CARE);
            glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_FALSE);
            glfwSetWindowPos(window, x, y);
            glfwSetWindowSize(window, mode->width, mode->height);
            break;

        default:
        {
            const int width = min(WINDOW_WIDTH, mode->width * 3 / 4);
            const int height = min(WINDOW_HEIGHT, mode->height * 3 / 4);
            glfwSetWindowAttrib(window, GLFW_DECORATED, GLFW_TRUE);
            glfwSetWindowMonitor(window, NULL, x + (mode->width - width) / 2, y + (mode->height - height) / 2, width, height, GLFW_DONT_CARE);
            break;
        }
    }

    char title[128];
    snprintf(title, sizeof(title), "GLFW prototype: %s, %s", present_names[present], screen_names[screen]);
    glfwSetWindowTitle(window, title);
}

static void on_framebuffer_size(GLFWwindow* target, int width, int height)
{
    (void)target;
    Platform_atomic_store(&viewport, (long)width << 16 | height);
}

static void on_cursor(GLFWwindow* target, double x, double y)
{
    (void)target;
    Platform_atomic_store(&pointer, (long)max(x, 0.0) << 16 | ((long)max(y, 0.0) & 0xffff));
}

static void on_content_scale(GLFWwindow* target, float x, float y)
{
    int width;
    int height;
    int pixels_width;
    int pixels_height;
    glfwGetWindowSize(target, &width, &height);
    glfwGetFramebufferSize(target, &pixels_width, &pixels_height);
    printf("Scale changed to %.2f x %.2f: window %d x %d, %d x %d pixels\n", x, y, width, height, pixels_width, pixels_height);
}

static void show_ui(bool shown)
{
    ui_visible = shown;

    if (shown)
    {
        // At the right, without covering the marks
        GLFWmonitor* monitor = get_monitor();
        int x;
        int y;
        glfwGetMonitorPos(monitor, &x, &y);
        glfwSetWindowPos(ui_window, x + glfwGetVideoMode(monitor)->width - UI_WIDTH, y + UI_HEIGHT);
        glfwShowWindow(ui_window);
    }

    Platform_atomic_store(&ui_shown, shown);

    if (!shown)
    {
        glfwHideWindow(ui_window);
    }
}

static void on_key(GLFWwindow* target, int key, int scancode, int action, int mods)
{
    (void)scancode;
    (void)mods;

    if (action != GLFW_PRESS)
    {
        return;
    }

    switch (key)
    {
        case GLFW_KEY_1:
        case GLFW_KEY_2:
        case GLFW_KEY_3:
        case GLFW_KEY_4: requested_present = (Present)(key - GLFW_KEY_1); break;
        case GLFW_KEY_B: requested_screen = screen == SCREEN_BORDERLESS ? SCREEN_WINDOW : SCREEN_BORDERLESS; break;
        case GLFW_KEY_F: requested_screen = screen == SCREEN_FULL ? SCREEN_WINDOW : SCREEN_FULL; break;
        case GLFW_KEY_M: requested_monitor = monitor_index + 1; break;
        case GLFW_KEY_U: show_ui(!ui_visible); break;
        case GLFW_KEY_ESCAPE:
            if (screen == SCREEN_WINDOW)
            {
                glfwSetWindowShouldClose(target, GLFW_TRUE);
            }

            requested_screen = SCREEN_WINDOW;
            break;

        default: break;
    }
}

static void stop(void)
{
    if (thread != NULL)
    {
        Platform_atomic_store(&running, false);
        Platform_thread_wait_from_window(thread);
        thread = NULL;
    }

    if (ui_window != NULL)
    {
        glfwDestroyWindow(ui_window);
        ui_window = NULL;
    }

    if (window != NULL)
    {
        glfwDestroyWindow(window);
        window = NULL;
    }
}

// The number of buffers can't be changed in a window, so changing the way of showing the frames makes new ones
static bool start(void)
{
    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_ALPHA_BITS, 0);
    glfwWindowHint(GLFW_DEPTH_BITS, 0);
    glfwWindowHint(GLFW_STENCIL_BITS, 0);
    glfwWindowHint(GLFW_DOUBLEBUFFER, present != PRESENT_SINGLE);
    glfwWindowHint(GLFW_AUTO_ICONIFY, GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    window = glfwCreateWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "GLFW prototype", NULL, NULL);
    if (window == NULL)
    {
        return false;
    }

    ui_window = glfwCreateWindow(UI_WIDTH, UI_HEIGHT, "GLFW prototype: UI", NULL, window);
    if (ui_window == NULL)
    {
        return false;
    }

    glfwSetKeyCallback(window, on_key);
    glfwSetKeyCallback(ui_window, on_key);
    glfwSetCursorPosCallback(window, on_cursor);
    glfwSetFramebufferSizeCallback(window, on_framebuffer_size);
    glfwSetWindowContentScaleCallback(window, on_content_scale);

    glfwMakeContextCurrent(window);
    if (!gladLoadGL(glfwGetProcAddress))
    {
        return false;
    }

    static bool described = false;
    if (!described)
    {
        printf("OpenGL %s, %s\n", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
        described = true;
    }

    glfwMakeContextCurrent(NULL);

    int width;
    int height;
    glfwGetFramebufferSize(window, &width, &height);
    on_framebuffer_size(window, width, height);

    set_screen(screen);

    glfwShowWindow(window);

    show_ui(ui_visible);

    Platform_atomic_store(&running, true);
    thread = Platform_thread_start(render_run, NULL);
    return thread != NULL;
}

static bool apply_requests(void)
{
    if (requested_monitor != monitor_index)
    {
        monitor_index = requested_monitor;
        set_screen(screen);
    }

    if (requested_screen != screen)
    {
        set_screen(requested_screen);
    }

    if (requested_present != present)
    {
        stop();
        present = requested_present;
        return start();
    }

    return true;
}
#pragma endregion

#pragma region Measures
typedef struct
{
    int x;
    int top;
    int bottom;
    Platform_Atomic finished;
    Screen_reader_Result result;
} Measure;

static void measure_run(void* data)
{
    Measure* measure = data;
    Screen_reader_run(measure->x, measure->top, measure->bottom, MEASURE_MILLISECONDS, &measure->result);
    Platform_atomic_store(&measure->finished, true);
}

static void process_events_for(int milliseconds)
{
    const int64_t end_tick = Platform_get_ticks() + milliseconds * PLATFORM_TICKS_PER_MILLISECOND;
    while (Platform_get_ticks() < end_tick && !glfwWindowShouldClose(window))
    {
        glfwWaitEventsTimeout(EVENTS_SECONDS);
    }
}

static double to_milliseconds(int64_t ticks)
{
    return (double)ticks / (double)PLATFORM_TICKS_PER_MILLISECOND;
}

// How long each frame stayed on the monitor, the frames that never reached it, and the time from starting to draw a frame until it's shown
static void print_result(const Screen_reader_Result* result)
{
    // The display driver takes the monitor to show the window directly and the reading makes it go back, again and again
    if (result->restarts > 0)
    {
        printf("  not measurable: Windows closed the reading %d times, the window is probably shown without the composition of the desktop\n", result->restarts);
        return;
    }

    if (result->error[0] != 0 || result->frame_count < 3)
    {
        printf("  not measured: %s\n", result->error[0] != 0 ? result->error : "no frames were found on the monitor");
        return;
    }

    const int count = result->frame_count - 1;
    int regular = 0;
    int lost = 0;
    double shortest = 1e9;
    double longest = 0.0;
    double latency = 0.0;
    double longest_latency = 0.0;

    for (int i = 0; i < count; i++)
    {
        const Screen_reader_Frame* frame = &result->frames[i];
        const double time = to_milliseconds(frame[1].tick - frame[0].tick);
        const double frame_latency = to_milliseconds(frame->tick - start_ticks[frame->frame]);

        lost += (uint16_t)(frame[1].frame - frame[0].frame) - 1;
        regular += time > 1000.0 / FRAMES_PER_SECOND - 2.0 && time < 1000.0 / FRAMES_PER_SECOND + 2.0;
        shortest = min(shortest, time);
        longest = max(longest, time);
        latency += frame_latency;
        longest_latency = max(longest_latency, frame_latency);
    }

    const double seconds = to_milliseconds(result->frames[count].tick - result->frames[0].tick) / 1000.0;
    printf("  %5.1f shown/s  %3d lost  %5.1f %% for 20 ms  %5.1f to %5.1f ms  latency %5.1f, max %5.1f ms  %d of %d updates incomplete\n",
           count / seconds, lost, 100.0 * regular / count, shortest, longest, latency / count, longest_latency, result->incomplete, result->updates);
}

static bool measure_all(void)
{
    static Measure measure;

    for (int with_ui = 0; with_ui < 2; with_ui++)
    {
        for (int i = 0; i < SCREEN_COUNT * PRESENT_COUNT; i++)
        {
            // The second window only in the window mode
            if (with_ui && i % SCREEN_COUNT != SCREEN_WINDOW)
            {
                continue;
            }

            stop();
            present = requested_present = (Present)(i / SCREEN_COUNT);
            screen = requested_screen = (Screen)(i % SCREEN_COUNT);
            ui_visible = with_ui;
            if (!start())
            {
                return false;
            }

            process_events_for(SETTLE_MILLISECONDS);
            Platform_atomic_store(&render_microseconds, 0);
            Platform_atomic_store(&render_total, 0);

            int height;
            glfwGetWindowPos(window, &measure.x, &measure.top);
            glfwGetFramebufferSize(window, NULL, &height);
            measure.bottom = measure.top + height - MARK_CELL_SIZE;
            Platform_atomic_store(&measure.finished, false);

            const long first_frame = Platform_atomic_load(&frames_rendered);
            const int64_t start_tick = Platform_get_ticks();

            Platform_Thread* reader = Platform_thread_start(measure_run, &measure);
            while (reader != NULL && !Platform_atomic_load(&measure.finished))
            {
                glfwWaitEventsTimeout(EVENTS_SECONDS);
            }

            const long frames = Platform_atomic_load(&frames_rendered) - first_frame;
            const double rate = (double)frames * 1000.0 / to_milliseconds(Platform_get_ticks() - start_tick);
            if (reader != NULL)
            {
                Platform_thread_wait_from_window(reader);
            }

            printf("%-15s %-11s%s: %.1f frames/s, drawn in %.2f ms, max %.2f ms\n", present_names[present], screen_names[screen], with_ui ? " + UI" : "",
                   rate, (double)Platform_atomic_load(&render_total) / 1000.0 / max(frames, 1), (double)Platform_atomic_load(&render_microseconds) / 1000.0);
            print_result(&measure.result);
            fflush(stdout);

            if (glfwWindowShouldClose(window))
            {
                return true;
            }
        }
    }

    return true;
}
#pragma endregion

static void print_monitors(void)
{
    int count;
    GLFWmonitor** monitors = glfwGetMonitors(&count);

    for (int i = 0; i < count; i++)
    {
        const GLFWvidmode* mode = glfwGetVideoMode(monitors[i]);
        float scale_x;
        float scale_y;
        glfwGetMonitorContentScale(monitors[i], &scale_x, &scale_y);
        printf("Monitor %d: %s, %d x %d, %d Hz, scale %.2f\n", i, glfwGetMonitorName(monitors[i]), mode->width, mode->height, mode->refreshRate, scale_x);
    }

    printf("Windows composes the desktop at %.2f Hz\n", Screen_reader_get_composition_rate());
}

int main(int argc, char** argv)
{
    bool measure = false;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "--measure") == 0)
        {
            measure = true;
        }
        else if (strcmp(argv[i], "--monitor") == 0 && i + 1 < argc)
        {
            requested_monitor = monitor_index = atoi(argv[++i]);
        }
        else
        {
            printf("Usage: glfw_prototype [--measure] [--monitor n]\n");
            return 1;
        }
    }

    glfwSetErrorCallback(on_error);
    if (!glfwInit())
    {
        return 1;
    }

    printf("GLFW %s\n", glfwGetVersionString());
    print_monitors();

    bool ok;
    if (measure)
    {
        ok = measure_all();
    }
    else
    {
        printf("1 single buffer, 2 swap, 3 swap + vsync, 4 vsync without queue, B borderless, F full screen, U second window, M next monitor, ESC exit\n");
        fflush(stdout);

        ok = start();
        while (ok && !glfwWindowShouldClose(window))
        {
            glfwWaitEventsTimeout(EVENTS_SECONDS);
            ok = apply_requests();
        }
    }

    stop();
    glfwTerminate();
    return ok ? 0 : 1;
}
