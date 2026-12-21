#include "ui_line.h"

#include <string.h>
#include "glad/gl.h"
#include "shaders.h"
#include "resources.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static GLuint shader_id;
static GLint u_resolution;
static GLint u_color;
static GLuint VAO = 0;
static GLuint VBO = 0;

static float cached_screen_width  = -1.0f;
static float cached_screen_height = -1.0f;
static float cached_color[4]      = { -1.0f, -1.0f, -1.0f, -1.0f };

void UI_line_init(void)
{
    shader_id = Shader_compile(IDR_SHADER_LINE_VERT, IDR_SHADER_LINE_FRAG);
    u_resolution = glGetUniformLocation(shader_id, "u_resolution");
    u_color = glGetUniformLocation(shader_id, "u_color");

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);

    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

void UI_line_clean_up(void)
{
    glDeleteVertexArrays(1, &VAO);
    glDeleteBuffers(1, &VBO);
    glDeleteProgram(shader_id);
}

void UI_line_render(float x1, float y1, float x2, float y2, const float* color_rgba)
{
    UI_line_render_batch((const float[]){ x1, y1, x2, y2 }, 1, color_rgba);
}

void UI_line_render_batch(const float* lines, int line_count, const float* color_rgba)
{
    if (line_count <= 0)
    {
        return;
    }

    glUseProgram(shader_id);

    const float screen_width = UI_viewport_width;
    const float screen_height = UI_viewport_height;
    if (Settings_current.windows.ui_detached || screen_width != cached_screen_width || screen_height != cached_screen_height)
    {
        glUniform2f(u_resolution, screen_width, screen_height);
        cached_screen_width = screen_width;
        cached_screen_height = screen_height;
    }

    const float color[4] = {color_rgba[0], color_rgba[1], color_rgba[2], color_rgba[3] * UI_theme_alpha};
    if (memcmp(cached_color, color, sizeof(cached_color)) != 0)
    {
        glUniform4fv(u_color, 1, color);
        memcpy(cached_color, color, sizeof(cached_color));
    }

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)line_count * 4 * sizeof(float), lines, GL_STREAM_DRAW);
    glDrawArrays(GL_LINES, 0, line_count * 2);
}
