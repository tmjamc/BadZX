#include "display.h"

#include <stddef.h>
#include "win_app.h"
#include "shaders.h"
#include "glad/wgl.h"
#include "settings.h"
#include "ula.h"
#include "models.h"
#include "resources.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ATTRIB_POSITION     0
#define ATTRIB_UV           1
#define INDEX_COUNT         6
#define FRAMES_PER_SECOND   50.0f
#define TEXTURE_WIDTH       ((float)ULA_FRAME_WIDTH)
#define TEXTURE_HEIGHT      ((float)ULA_FRAME_HEIGHT)
#define JAILBARS_VERTEX_COUNT   4
#define BUS_NOISE_TEXTURE_UNIT  1

enum
{
    CONTEXT_MAIN,
    CONTEXT_UI
};

enum
{
    BOTTOM_LEFT,
    TOP_LEFT,
    BOTTOM_RIGHT,
    TOP_RIGHT,
    VERTEX_COUNT
};

typedef struct
{
    float x;
    float y;
    float u;
    float v;
} Vertex;

float Display_viewport_width;
float Display_viewport_height;

static HDC main_dc = NULL;
static HDC ui_dc = NULL;
static HGLRC tmp_ctx = NULL;
static HGLRC gl_ctx = NULL;
static int current_context = CONTEXT_MAIN;
static GLuint texture;
static GLuint jailbars_frame_texture;      // The frame with the jailbars applied, drawn by jailbars_shader_id
static GLuint jailbars_framebuffer;
static GLuint jailbars_shader_id;
static GLint u_jailbars_level;
static GLint u_bus_noise_level;
static GLint u_power_ripple_level;
static GLint u_noise_time;
static GLint u_line_pixels;
static GLuint bus_noise_texture;           // The noise of the CPU's bus (ULA_bus_noise), one texel per T-state
static GLuint VAO;
static GLuint VBO;
static GLuint EBO;
static GLuint shader_id;
static int shader_resource_id;
static bool viewport_changed = false;
static bool shader_changed = false;
static bool full_screen_changed = false;
static int u_time = -1;
static WINDOWPLACEMENT wp;

static Vertex vertices[VERTEX_COUNT] =
{
    { -1.0f, -1.0f, 0.0f, 1.0f },
    { -1.0f,  1.0f, 0.0f, 0.0f },
    {  1.0f, -1.0f, 1.0f, 1.0f },
    {  1.0f,  1.0f, 1.0f, 0.0f },
};

static const uint32_t indices[INDEX_COUNT] =
{
    0u, 1u, 3u,
    3u, 2u, 0u
};
static float screen_x;
static float screen_y;
static int u_viewport_size;

static void make_context_current(int context, HDC dc)
{
    if (current_context == context)
    {
        return;
    }

    wglMakeCurrent(dc, gl_ctx);
    current_context = context;
}

static void enter_full_screen(void)
{
    wp.length = sizeof(wp);
    GetWindowPlacement(WinApp_main_window, &wp);

    WinApp_save_main_window_rect(&wp.rcNormalPosition);

    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfo(MonitorFromWindow(WinApp_main_window, MONITOR_DEFAULTTOPRIMARY), &mi);

    LONG_PTR style = GetWindowLongPtr(WinApp_main_window, GWL_STYLE);
    style &= ~WS_OVERLAPPEDWINDOW;
    SetWindowLongPtr(WinApp_main_window, GWL_STYLE, style);

    SetWindowPos(WinApp_main_window, HWND_TOP,
                 mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left,
                 mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}

static void leave_full_screen(void)
{
    SetWindowLongPtr(WinApp_main_window, GWL_STYLE, WS_OVERLAPPEDWINDOW);

    wp.flags &= ~WPF_RESTORETOMAXIMIZED;
    wp.showCmd = SW_SHOWNORMAL;
    SetWindowPlacement(WinApp_main_window, &wp);
}

static void update_full_screen(void)
{
    if (Settings_current.display.full_screen)
    {
        enter_full_screen();
    }
    else
    {
        leave_full_screen();
    }

    RECT rect;
    GetClientRect(WinApp_main_window, &rect);
    Display_set_viewport((float)(rect.right - rect.left), (float)(rect.bottom - rect.top));
}

static void update_shader(void)
{
    if (shader_id != 0)
    {
        glDeleteProgram(shader_id);
    }

    shader_id = Shader_compile(shader_resource_id, shader_resource_id + 1);

    glUseProgram(shader_id);
    glUniform2f(glGetUniformLocation(shader_id, "u_frame_size"), TEXTURE_WIDTH, TEXTURE_HEIGHT);
    u_viewport_size = glGetUniformLocation(shader_id, "u_viewport_size");
    u_time = glGetUniformLocation(shader_id, "u_time");

    viewport_changed = true;
}

static void update_screen_quad(void)
{
    const float clip_width = (float)(ULA_FRAME_BORDER - Settings_current.display.horizontal_border_size) / TEXTURE_WIDTH;
    const float clip_height = (float)(ULA_FRAME_BORDER - Settings_current.display.vertical_border_size) / TEXTURE_HEIGHT;

    const float visible_width = TEXTURE_WIDTH - TEXTURE_WIDTH * clip_width * 2.0f;
    const float visible_height = TEXTURE_HEIGHT - TEXTURE_HEIGHT * clip_height * 2.0f;

    float calc_width;
    float calc_height;

    if (Display_viewport_width / visible_width > Display_viewport_height / visible_height)
    {
        calc_height = Display_viewport_height;
        calc_width = (Display_viewport_height * visible_width) / visible_height;
        screen_x = (Display_viewport_width - calc_width) / 2.0f;
        screen_y = 0.0f;
    }
    else
    {
        calc_height = (Display_viewport_width * visible_height) / visible_width;
        calc_width = Display_viewport_width;
        screen_y = (Display_viewport_height - calc_height) / 2.0f;
        screen_x = 0.0f;
    }

    const float x_left = screen_x * 2.0f / Display_viewport_width - 1.0f;
    const float x_right = (screen_x + calc_width) * 2.0f / Display_viewport_width - 1.0f;
    const float y_bottom = screen_y * 2.0f / Display_viewport_height - 1.0f;
    const float y_top = (screen_y + calc_height) * 2.0f / Display_viewport_height - 1.0f;

    const float u_left = clip_width;
    const float u_right = 1.0f - clip_width;
    const float v_bottom = 1.0f - clip_height;
    const float v_top = clip_height;

    vertices[BOTTOM_LEFT] = (Vertex){ x_left, y_bottom, u_left, v_bottom };
    vertices[TOP_LEFT] = (Vertex){ x_left, y_top, u_left, v_top };
    vertices[BOTTOM_RIGHT] = (Vertex){ x_right, y_bottom, u_right, v_bottom };
    vertices[TOP_RIGHT] = (Vertex){ x_right, y_top, u_right, v_top };
}

static GLuint create_texture(GLint filter)
{
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);

    return id;
}

// The jailbars and the bus noise are drawn on the GPU into a copy of the frame that the display shader then reads
static void init_jailbars(void)
{
    bus_noise_texture = create_texture(GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, ULA_BUS_NOISE_WIDTH, ULA_FRAME_HEIGHT, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    jailbars_frame_texture = create_texture(GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    glGenFramebuffers(1, &jailbars_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, jailbars_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, jailbars_frame_texture, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    jailbars_shader_id = Shader_compile(IDR_SHADER_JAILBARS_VERT, IDR_SHADER_JAILBARS_FRAG);
    glUseProgram(jailbars_shader_id);
    glUniform1i(glGetUniformLocation(jailbars_shader_id, "u_frame"), 0);
    glUniform1i(glGetUniformLocation(jailbars_shader_id, "u_bus_noise"), BUS_NOISE_TEXTURE_UNIT);
    u_jailbars_level = glGetUniformLocation(jailbars_shader_id, "u_jailbars_level");
    u_bus_noise_level = glGetUniformLocation(jailbars_shader_id, "u_bus_noise_level");
    u_power_ripple_level = glGetUniformLocation(jailbars_shader_id, "u_power_ripple_level");
    u_noise_time = glGetUniformLocation(jailbars_shader_id, "u_time");
    u_line_pixels = glGetUniformLocation(jailbars_shader_id, "u_line_pixels");
}

// Returns the texture to show: the frame with the jailbars applied (the frame texture is bound to unit 0)
static GLuint apply_jailbars(bool jailbars, bool bus_noise, bool power_ripple)
{
    if (bus_noise)
    {
        glActiveTexture(GL_TEXTURE0 + BUS_NOISE_TEXTURE_UNIT);
        glBindTexture(GL_TEXTURE_2D, bus_noise_texture);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ULA_BUS_NOISE_WIDTH, ULA_FRAME_HEIGHT, GL_RED, GL_UNSIGNED_BYTE, ULA_bus_noise);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glActiveTexture(GL_TEXTURE0);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, jailbars_framebuffer);
    glViewport(0, 0, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT);
    glUseProgram(jailbars_shader_id);
    glUniform1f(u_jailbars_level, jailbars ? (float)Settings_current.display.jailbars / SETTINGS_DISPLAY_NOISE_LEVELS : 0.0f);
    glUniform1f(u_bus_noise_level, bus_noise ? (float)Settings_current.display.bus_noise / SETTINGS_DISPLAY_NOISE_LEVELS : 0.0f);
    glUniform1f(u_power_ripple_level, power_ripple ? (float)Settings_current.display.power_ripple / SETTINGS_DISPLAY_NOISE_LEVELS : 0.0f);
    glUniform1f(u_noise_time, (float)ULA_current_frame / FRAMES_PER_SECOND);
    glUniform1f(u_line_pixels, (float)(Model_current->tacts_per_line * 2));
    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, JAILBARS_VERTEX_COUNT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, (int)Display_viewport_width, (int)Display_viewport_height);

    return jailbars_frame_texture;
}

bool Display_init(void)
{
    main_dc = GetDC(WinApp_main_window);
    if (main_dc == NULL)
    {
        return WinApp_show_error("Error getting main window device context");
    }

    ui_dc = GetDC(WinApp_ui_window);
    if (ui_dc == NULL)
    {
        return WinApp_show_error("Error getting ui window device context");
    }

    PIXELFORMATDESCRIPTOR pfd = { 0 };
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_SUPPORT_OPENGL | PFD_DEPTH_DONTCARE | PFD_DOUBLEBUFFER_DONTCARE;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.iLayerType = PFD_MAIN_PLANE;

    const int format = ChoosePixelFormat(main_dc, &pfd);
    if (format == 0 || SetPixelFormat(main_dc, format, &pfd) == FALSE || SetPixelFormat(ui_dc, format, &pfd) == FALSE)
    {
        return WinApp_show_error("Error setting pixel format");
    }

    tmp_ctx = wglCreateContext(main_dc);
    if (tmp_ctx == NULL)
    {
        return WinApp_show_error("Error creating temporary OpenGL context");
    }

    if (wglMakeCurrent(main_dc, tmp_ctx) == FALSE)
    {
        return WinApp_show_error("Error activating temporary OpenGL context");
    }

    if (!gladLoaderLoadWGL(main_dc) || wglCreateContextAttribsARB == NULL)
    {
        return WinApp_show_error("Error loading required WGL extensions");
    }

    const int attributes[] =
    {
        WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
        WGL_CONTEXT_MINOR_VERSION_ARB, 3,
        WGL_CONTEXT_FLAGS_ARB, WGL_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB,
        0
    };

    gl_ctx = wglCreateContextAttribsARB(main_dc, NULL, attributes);
    if (gl_ctx == NULL)
    {
        return WinApp_show_error("Error creating OpenGL 3.3 context");
    }

    wglMakeCurrent(main_dc, NULL);
    wglDeleteContext(tmp_ctx);
    tmp_ctx = NULL;

    if (wglMakeCurrent(main_dc, gl_ctx) == FALSE)
    {
        return WinApp_show_error("Error activating OpenGL context");
    }

    if (!gladLoaderLoadGL())
    {
        return WinApp_show_error("GLAD loader failed");
    }

    wglMakeCurrent(main_dc, NULL);

    return true;
}

// Called by Main_clean_up also when Display_init failed
void Display_clean_up(void)
{
    if (gl_ctx != NULL)
    {
        wglDeleteContext(gl_ctx);
        gl_ctx = NULL;
    }

    if (tmp_ctx != NULL)
    {
        wglDeleteContext(tmp_ctx);
        tmp_ctx = NULL;
    }

    if (main_dc != NULL)
    {
        wglMakeCurrent(main_dc, NULL);
        ReleaseDC(WinApp_main_window, main_dc);
        main_dc = NULL;
    }

    if (ui_dc != NULL)
    {
        wglMakeCurrent(ui_dc, NULL);
        ReleaseDC(WinApp_ui_window, ui_dc);
        ui_dc = NULL;
    }
}

void Display_in_thread_init(void)
{
    wglMakeCurrent(main_dc, gl_ctx);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glVertexAttribPointer(ATTRIB_POSITION, 2, GL_FLOAT, GL_FALSE, (int)sizeof(vertices[0]), (const void*)offsetof(Vertex, x));
    glEnableVertexAttribArray(ATTRIB_POSITION);

    glVertexAttribPointer(ATTRIB_UV, 2, GL_FLOAT, GL_FALSE, (int)sizeof(vertices[0]), (const void*)offsetof(Vertex, u));
    glEnableVertexAttribArray(ATTRIB_UV);

    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    init_jailbars();

    glClear(GL_COLOR_BUFFER_BIT);
    glFlush();

    viewport_changed = true;

    Display_set_shader(Settings_current.display.shader_id);
}

void Display_in_thread_render(void)
{
    if (full_screen_changed)
    {
        update_full_screen();
        full_screen_changed = false;
    }

    if (shader_changed)
    {
        update_shader();
        shader_changed = false;
    }

    bool update_screen_parameters = false;

    if (viewport_changed || Settings_current.windows.ui_detached)
    {
        viewport_changed = false;

        glViewport(0, 0, (int)Display_viewport_width, (int)Display_viewport_height);
        glUniform2f(u_viewport_size, Display_viewport_width, Display_viewport_height);

        update_screen_parameters = true;
    }

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glBindTexture(GL_TEXTURE_2D, texture);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT, GL_BGRA, GL_UNSIGNED_BYTE, ULA_frame);

    // Not with the sharp pixels, which show the frame as it is
    const bool shaded = Settings_current.display.shader_id != DISPLAY_SHADER_ID_SHARP;
    const bool jailbars = shaded && Settings_current.display.jailbars > 0 && Model_current->has_jailbars;
    const bool bus_noise = shaded && ULA_bus_noise != NULL;
    const bool power_ripple = shaded && Settings_current.display.power_ripple > 0;
    if (jailbars || bus_noise || power_ripple)
    {
        glBindTexture(GL_TEXTURE_2D, apply_jailbars(jailbars, bus_noise, power_ripple));
    }

    if (update_screen_parameters)
    {
        update_screen_quad();
    }

    glUseProgram(shader_id);

    if (Settings_current.display.shader_id == DISPLAY_SHADER_ID_CRT_TV_RF)
    {
        glUniform1f(u_time, (float)ULA_current_frame / FRAMES_PER_SECOND);
    }

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
    glDrawElements(GL_TRIANGLES, INDEX_COUNT, GL_UNSIGNED_INT, NULL);
}

void Display_in_thread_clean_up(void)
{
    glDeleteTextures(1, &texture);
    glDeleteTextures(1, &jailbars_frame_texture);
    glDeleteTextures(1, &bus_noise_texture);
    glDeleteFramebuffers(1, &jailbars_framebuffer);
    glDeleteProgram(jailbars_shader_id);
    glDeleteBuffers(1, &EBO);
    glDeleteBuffers(1, &VBO);
    glDeleteVertexArrays(1, &VAO);
    glDeleteProgram(shader_id);
    wglMakeCurrent(main_dc, NULL);
}

void Display_set_viewport(float width, float height)
{
    Display_viewport_width = width;
    Display_viewport_height = height;
    viewport_changed = true;
}

void Display_set_shader(int resource_id)
{
    shader_resource_id = resource_id;
    shader_changed = true;
}

void Display_set_full_screen(bool full_screen)
{
    Settings_current.display.full_screen = full_screen;
    full_screen_changed = true;
}

void Display_set_main_gl_context(void)
{
    make_context_current(CONTEXT_MAIN, main_dc);
}

void Display_set_ui_gl_context(void)
{
    make_context_current(CONTEXT_UI, ui_dc);
}
