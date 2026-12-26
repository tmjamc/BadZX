#include "ui_line.h"

#include "glad/gl.h"
#include "shaders.h"
#include "resources.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "settings.h"
#include "ui_uniform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static GLuint shader_id;
static GLint u_resolution;
static GLint u_offset;
static GLint u_color;
static GLuint VAO = 0;
static GLuint VBO = 0;

static float cached_resolution[2] = { -1.0f, -1.0f };
static float cached_color[4]      = { -1.0f, -1.0f, -1.0f, -1.0f };

void UI_line_init(void)
{
    shader_id = Shader_compile(IDR_SHADER_LINE_VERT, IDR_SHADER_LINE_FRAG);
    u_resolution = glGetUniformLocation(shader_id, "u_resolution");
    u_offset = glGetUniformLocation(shader_id, "u_offset");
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
    UI_line_render_batch((const float[]){ UI_to_pixels(x1) / UI_scale, UI_to_pixels(y1) / UI_scale, UI_to_pixels(x2) / UI_scale, UI_to_pixels(y2) / UI_scale }, 1, color_rgba);
}

void UI_line_render_batch(const float* lines, int line_count, const float* color_rgba)
{
    if (line_count <= 0)
    {
        return;
    }

    glUseProgram(shader_id);

    ui_uniform_set_resolution(u_resolution, cached_resolution, UI_viewport_width, UI_viewport_height);
    ui_uniform_set_color(u_color, cached_color, color_rgba);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)line_count * 4 * sizeof(float), lines, GL_STREAM_DRAW);

    // OpenGL only draws lines of one pixel: the thicker ones are drawn several times
    const int thickness = (int)roundf(UI_scale);
    for (int i = 0; i < thickness * thickness; i++)
    {
        glUniform2f(u_offset, (float)(i % thickness) / UI_scale, (float)(i / thickness) / UI_scale);
        glDrawArrays(GL_LINES, 0, line_count * 2);
    }
}
