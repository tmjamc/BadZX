#include "ui_rect.h"

#include <string.h>
#include "glad/gl.h"
#include "resources.h"
#include "shaders.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static GLuint  shader_rect_id;
static GLint   u_resolution;
static GLint   u_rect_pos;
static GLint   u_rect_size;
static GLint   u_corner_radius;
static GLint   u_title_bar_height;
static GLint   u_border_width;
static GLint   u_background_rgba;
static GLint   u_title_bar_background_rgba;
static GLint   u_border_rgba;
static GLint   u_shadow_rgba;

static float   cached_screen_width                 = -1.0f;
static float   cached_screen_height                = -1.0f;
static float   cached_title_bar_height             = -1.0f;
static float   cached_corner_radius                = -1.0f;
static float   cached_border_width                 = -1.0f;
static float   cached_text_rgba[4]                 = { -1.0f, -1.0f, -1.0f, -1.0f };
static float   cached_title_bar_background_rgba[4] = { -1.0f, -1.0f, -1.0f, -1.0f };
static float   cached_border_rgba[4]               = { -1.0f, -1.0f, -1.0f, -1.0f };
static bool    cached_drop_shadow                  = false;

static GLuint  shader_darken_id;
static GLint   u_darken_amount;

static float   cached_darken_amount                = -1.0f;

static GLuint VAO = 0;

void UI_rect_init(void)
{
    shader_rect_id              = Shader_compile(IDR_SHADER_RECT_VERT, IDR_SHADER_RECT_FRAG);
    u_resolution                = glGetUniformLocation(shader_rect_id, "u_resolution");
    u_rect_pos                  = glGetUniformLocation(shader_rect_id, "u_rect_pos");
    u_rect_size                 = glGetUniformLocation(shader_rect_id, "u_rect_size");
    u_corner_radius             = glGetUniformLocation(shader_rect_id, "u_corner_radius");
    u_title_bar_height          = glGetUniformLocation(shader_rect_id, "u_title_bar_height");
    u_border_width              = glGetUniformLocation(shader_rect_id, "u_border_width");
    u_background_rgba           = glGetUniformLocation(shader_rect_id, "u_background_rgba");
    u_title_bar_background_rgba = glGetUniformLocation(shader_rect_id, "u_title_bar_background_rgba");
    u_border_rgba               = glGetUniformLocation(shader_rect_id, "u_border_rgba");
    u_shadow_rgba               = glGetUniformLocation(shader_rect_id, "u_shadow_rgba");
    shader_darken_id            = Shader_compile(IDR_SHADER_DARKEN_VERT, IDR_SHADER_DARKEN_FRAG);
    u_darken_amount             = glGetUniformLocation(shader_darken_id, "u_darken_amount");

    glGenVertexArrays(1, &VAO);
    glBindVertexArray(VAO);
    glBindVertexArray(0);
}

void UI_rect_clean_up(void)
{
    glDeleteProgram(shader_rect_id);
    glDeleteProgram(shader_darken_id);
    glDeleteVertexArrays(1, &VAO);
}

void UI_rect_render(float x, float y, float width, float height, float corner_radius, float title_bar_height, float border_width, const float background_rgba[4], const float title_bar_background_rgba[4], const float border_rgba[4], bool drop_shadow)
{
    glUseProgram(shader_rect_id);

    const float screen_width = UI_viewport_width;
    const float screen_height = UI_viewport_height;
    if (Settings_current.windows.ui_detached || screen_width != cached_screen_width || screen_height != cached_screen_height)
    {
        glUniform2f(u_resolution, screen_width, screen_height);
        cached_screen_width = screen_width;
        cached_screen_height = screen_height;
    }

    glUniform2f(u_rect_pos, x, y);
    glUniform2f(u_rect_size, width, height);

    if (corner_radius != cached_corner_radius)
    {
        glUniform1f(u_corner_radius, corner_radius);
        cached_corner_radius = corner_radius;
    }

    if (title_bar_height != cached_title_bar_height)
    {
        glUniform1f(u_title_bar_height, title_bar_height);
        cached_title_bar_height = title_bar_height;
    }

    if (border_width != cached_border_width)
    {
        glUniform1f(u_border_width, border_width);
        cached_border_width = border_width;
    }

    float color[4];

    color[0] = background_rgba[0];
    color[1] = background_rgba[1];
    color[2] = background_rgba[2];
    color[3] = background_rgba[3] * UI_theme_alpha;
    if (memcmp(cached_text_rgba, color, sizeof(cached_text_rgba)) != 0)
    {
        glUniform4f(u_background_rgba, color[0], color[1], color[2], color[3]);
        memcpy(cached_text_rgba, color, sizeof(cached_text_rgba));
    }

    color[0] = title_bar_background_rgba[0];
    color[1] = title_bar_background_rgba[1];
    color[2] = title_bar_background_rgba[2];
    color[3] = title_bar_background_rgba[3] * UI_theme_alpha;
    if (memcmp(cached_title_bar_background_rgba, color, sizeof(cached_title_bar_background_rgba)) != 0)
    {
        glUniform4f(u_title_bar_background_rgba, color[0], color[1], color[2], color[3]);
        memcpy(cached_title_bar_background_rgba, color, sizeof(cached_title_bar_background_rgba));
    }

    color[0] = border_rgba[0];
    color[1] = border_rgba[1];
    color[2] = border_rgba[2];
    color[3] = border_rgba[3] * UI_theme_alpha;
    if (memcmp(cached_border_rgba, color, sizeof(cached_border_rgba)) != 0)
    {
        glUniform4f(u_border_rgba, color[0], color[1], color[2], color[3]);
        memcpy(cached_border_rgba, color, sizeof(cached_border_rgba));
    }

    if (drop_shadow != cached_drop_shadow)
    {
        glUniform4f(u_shadow_rgba, 0.0f, 0.0f, 0.0f, drop_shadow ? 0.5f : 0.0f);
        cached_drop_shadow = drop_shadow;
    }

    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void UI_rect_darken_screen(float darken_amount)
{
    glUseProgram(shader_darken_id);

    if (darken_amount != cached_darken_amount)
    {
        glUniform1f(glGetUniformLocation(shader_darken_id, "u_darken_amount"), darken_amount);
        cached_darken_amount = darken_amount;
    }

    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}
