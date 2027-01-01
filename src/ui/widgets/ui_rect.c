#include "ui_rect.h"

#include "glad/gl.h"
#include "resources.h"
#include "shaders.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "settings.h"
#include "ui_uniform.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static GLuint  shader_rect_id;
static GLint   u_resolution;
static GLint   u_scale;
static GLint   u_rect_pos;
static GLint   u_rect_size;
static GLint   u_corner_radius;
static GLint   u_title_bar_height;
static GLint   u_border_width;
static GLint   u_background_rgba;
static GLint   u_title_bar_background_rgba;
static GLint   u_border_rgba;
static GLint   u_shadow_rgba;

static float   cached_resolution[2]                = { -1.0f, -1.0f };
static float   cached_scale                        = -1.0f;
static float   cached_title_bar_height             = -1.0f;
static float   cached_corner_radius                = -1.0f;
static float   cached_border_width                 = -1.0f;
static float   cached_background_rgba[4]           = { -1.0f, -1.0f, -1.0f, -1.0f };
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
    u_scale                     = glGetUniformLocation(shader_rect_id, "u_scale");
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

// The shader works in pixels
void UI_rect_render(float x, float y, float width, float height, float corner_radius, float title_bar_height, float border_width, const float background_rgba[4], const float title_bar_background_rgba[4], const float border_rgba[4], bool drop_shadow)
{
    glUseProgram(shader_rect_id);

    ui_uniform_set_resolution(u_resolution, cached_resolution, (float)UI_framebuffer_width, (float)UI_framebuffer_height);

    if (UI_scale != cached_scale)
    {
        glUniform1f(u_scale, UI_scale);
        cached_scale = UI_scale;
    }

    glUniform2f(u_rect_pos, UI_to_pixels(x), UI_to_pixels(y));
    glUniform2f(u_rect_size, UI_length_to_pixels(x, width), UI_length_to_pixels(y, height));

    corner_radius *= UI_scale;
    title_bar_height = UI_length_to_pixels(y, title_bar_height);
    border_width = UI_to_pixels(border_width);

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

    ui_uniform_set_color(u_background_rgba, cached_background_rgba, background_rgba);
    ui_uniform_set_color(u_title_bar_background_rgba, cached_title_bar_background_rgba, title_bar_background_rgba);
    ui_uniform_set_color(u_border_rgba, cached_border_rgba, border_rgba);

    if (drop_shadow != cached_drop_shadow)
    {
        glUniform4f(u_shadow_rgba, 0.0f, 0.0f, 0.0f, drop_shadow ? 0.5f : 0.0f);
        cached_drop_shadow = drop_shadow;
    }

    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// A rectangle of one color, without title bar, border or shadow
void UI_rect_fill(float x, float y, float width, float height, float corner_radius, const float rgba[4])
{
    UI_rect_render(x, y, width, height, corner_radius, 0.0f, 0.0f, rgba, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
}

// The border of a group of controls
void UI_rect_render_box(float x, float y, float width, float height)
{
    UI_rect_render(x, y, width, height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
}

void UI_rect_render_progress(float x, float y, float width, float progress)
{
    const float border = UI_theme_current->CONTROLS_BORDER_WIDTH;

    UI_rect_render(x, y, width, UI_PROGRESS_BAR_HEIGHT, 3.0f, 0.0f, border, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
    if (progress > 0.0f)
    {
        UI_rect_fill(x + border, y + border, (width - border * 2.0f) * progress, UI_PROGRESS_BAR_HEIGHT - border * 2.0f, 0.0f, UI_theme_current->PROGRESS_BAR_COLOR);
    }
}

void UI_rect_darken_screen(float darken_amount)
{
    glUseProgram(shader_darken_id);

    if (darken_amount != cached_darken_amount)
    {
        glUniform1f(u_darken_amount, darken_amount);
        cached_darken_amount = darken_amount;
    }

    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}
