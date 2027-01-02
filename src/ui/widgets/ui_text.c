#include "ui_text.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "glad/gl.h"
#include "resources.h"
#include "ui_text_glyphs.h"
#include "texture_atlas.h"
#include "texture_fonts_2x.h"
#define STBI_ONLY_GIF // Besides the .png, for the screens of the games
#include "stb_image.h"
#include "shaders.h"
#include "textures.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "settings.h"
#include "file.h"
#include "code_page.h"
#include "ui_uniform.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define VERTS_PER_GLYPH           6
#define GLYPHS_MAX                100 // Drawn at once: GLYPHS_MAX of text.vert
#define VECTORS_PER_GLYPH         2
#define MONO_ADVANCE              8.0f
#define MONO_BASELINE             15.0f
#define MONO_TEXT_SIZE            96
#define TEXTURE_2X_PIXELS         2.0f // Pixels of texture_2x.png per unit
#define IMAGE_SIZE_MAX            2048 // Of an image that doesn't come with BadZX

typedef struct
{
    float s0;
    float t0;
    float s1;
    float t1;
} GlyphUV;

// Two vectors of text.vert
typedef struct
{
    float x0;
    float y0;
    float x1;
    float y1;
    GlyphUV uv;
} GlyphQuad;

static const float font_space_width[UI_TEXT_FONT_ID_COUNT] = { 4.0f, 3.0f, MONO_ADVANCE, 0.0f };
static const float font_line_height[UI_TEXT_FONT_ID_COUNT] = { 24.0f, 19.0f, 20.0f, 20.0f };

// From the top of the line to the baseline
static const float font_baseline[UI_TEXT_FONT_LETTERS_COUNT] = { 18.0f, 17.0f, MONO_BASELINE };

static UI_TextGlyph glyphs_mono[256]; // From the table of the atlas builder

static const UI_TextGlyph* const glyphs[UI_TEXT_FONT_ID_COUNT] =
{
    UI_text_glyphs_large,
    UI_text_glyphs_small,
    glyphs_mono,
    UI_text_glyphs_icons
};

// The position of each font in the atlas, added to the one of its glyphs. The fixed width font and the icons have the position of each one
static const struct { float x, y; } font_origins[UI_TEXT_FONT_ID_COUNT] =
{
    { ATLAS_FONT_NORMAL_X, ATLAS_FONT_NORMAL_Y },
    { ATLAS_FONT_SMALL_X, ATLAS_FONT_SMALL_Y },
    { 0, 0 },
    { 0, 0 }
};

static GLint u_screen_size        = -1;
static float cached_resolution[2] = { -1.0f, -1.0f };
static GLint u_glyphs             = -1;
static GlyphQuad quads[GLYPHS_MAX];
static GlyphUV glyph_uv[UI_TEXT_FONT_ID_COUNT][256];
static GlyphUV glyph_uv_2x[UI_TEXT_FONT_LETTERS_COUNT][256];
static int8_t kerning_table[UI_TEXT_FONT_LETTERS_COUNT][256][256];

static GLuint texture             = 0;
static GLuint texture_2x          = 0; // For the scales other than 100 %, loaded the first time it's needed
static GLuint shader_id           = 0;
static GLuint VAO                 = 0;
static float texture_width;
static float texture_height;
static GLint u_text_rgba          = -1;
static float cached_text_rgba[4]  = { -1.0f, -1.0f, -1.0f, -1.0f };

static UI_TextFont current_font = UI_TEXT_FONT_ID_NORMAL;

#pragma region Fonts and textures
static void build_kerning_table(void)
{
    for (int i = 0; i < UI_TEXT_FONT_LETTERS_COUNT; i++)
    {
        for (int j = 0; j < UI_text_kerning_counts[i]; j++)
        {
            kerning_table[i][UI_text_kernings[i][j].first][UI_text_kernings[i][j].second] = UI_text_kernings[i][j].amount;
        }
    }
}

// Changes the current font if the character is a font code
static bool select_font(uint8_t c)
{
    if (c == UI_TEXT_FONT_NORMAL[0])
    {
        current_font = UI_TEXT_FONT_ID_NORMAL;
        return true;
    }

    if (c == UI_TEXT_FONT_SMALL[0])
    {
        current_font = UI_TEXT_FONT_ID_SMALL;
        return true;
    }

    if (c == UI_TEXT_FONT_MONO[0])
    {
        current_font = UI_TEXT_FONT_ID_MONO;
        return true;
    }

    if (c == UI_TEXT_FONT_ICONS[0])
    {
        current_font = UI_TEXT_FONT_ID_ICONS;
        return true;
    }

    return false;
}

static GLuint load_texture(int resource_id, GLint filter, float* width, float* height)
{
    int image_width = 0;
    int image_height = 0;
    uint8_t* image = UI_text_load_image(resource_id, &image_width, &image_height);

    const GLuint id = Texture_create(filter, filter);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image_width, image_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image);

    stbi_image_free(image);

    *width = (float)image_width;
    *height = (float)image_height;
    return id;
}

// The icons and the keyboard have the same texture coordinates in both textures
static void load_texture_2x(void)
{
    float width;
    float height;
    texture_2x = load_texture(IDR_TEXTURE_2X, GL_LINEAR, &width, &height);

    for (int i = 0; i < UI_TEXT_FONT_LETTERS_COUNT; i++)
    {
        for (int j = 0; j < 256; j++)
        {
            const Texture_Glyph* g = &texture_glyphs_2x[i][j];
            glyph_uv_2x[i][j] = (GlyphUV){ g->x / width, g->y / height, (g->x + g->width) / width, (g->y + g->height) / height };
        }
    }
}

uint8_t* UI_text_load_image(int resource_id, int* width, int* height)
{
    size_t size;
    const uint8_t* resource_bytes = File_get_resource(resource_id, "PNG", &size);

    int channels;
    return resource_bytes != NULL ? stbi_load_from_memory(resource_bytes, (int)size, width, height, &channels, 4) : NULL;
}

uint8_t* UI_text_decode_image(const uint8_t* data, size_t length, int* width, int* height)
{
    int channels;
    if (!stbi_info_from_memory(data, (int)length, width, height, &channels) || *width < 1 || *height < 1 || *width > IMAGE_SIZE_MAX || *height > IMAGE_SIZE_MAX)
    {
        return NULL;
    }
    return stbi_load_from_memory(data, (int)length, width, height, &channels, 4);
}
#pragma endregion

#pragma region Drawing the glyphs
static void begin_render(const float rgba[4])
{
    glUseProgram(shader_id);

    ui_uniform_set_resolution(u_screen_size, cached_resolution, UI_viewport_width, UI_viewport_height);
    ui_uniform_set_color(u_text_rgba, cached_text_rgba, rgba);

    glActiveTexture(GL_TEXTURE0);
    if (UI_scale != 1.0f && texture_2x == 0)
    {
        load_texture_2x();
    }
    glBindTexture(GL_TEXTURE_2D, UI_scale != 1.0f ? texture_2x : texture);

    glBindVertexArray(VAO);
}

// As uniforms, without a buffer: updating one for each text, in the middle of the picture, can be slow in full screen on some graphics cards
static void draw_quads(int count)
{
    glUniform4fv(u_glyphs, count * VECTORS_PER_GLYPH, (const float*)quads);
    glDrawArrays(GL_TRIANGLES, 0, count * VERTS_PER_GLYPH);
}

static void build_mono_glyphs(void)
{
    for (int i = 0; i < 256; i++)
    {
        const Texture_Glyph* g = &texture_glyphs_mono[i];
        if (g->width > 0)
        {
            glyphs_mono[i] = (UI_TextGlyph){ g->x, g->y, g->width, g->height, g->x_offset, MONO_BASELINE + g->y_offset, MONO_ADVANCE };
        }
    }
}
#pragma endregion

#pragma region Start and end
void UI_text_init(void)
{
    build_mono_glyphs();

    texture = load_texture(IDR_TEXTURE, GL_NEAREST, &texture_width, &texture_height);

    for (int i = 0; i < UI_TEXT_FONT_ID_COUNT; i++)
    {
        for (int j = 0; j < 256; j++)
        {
            if (glyphs[i][j].width == 0)
            {
                continue;
            }
            glyph_uv[i][j].s0 = (font_origins[i].x + glyphs[i][j].x) / texture_width;
            glyph_uv[i][j].s1 = glyph_uv[i][j].s0 + glyphs[i][j].width / texture_width;
            glyph_uv[i][j].t0 = (font_origins[i].y + glyphs[i][j].y) / texture_height;
            glyph_uv[i][j].t1 = glyph_uv[i][j].t0 + glyphs[i][j].height / texture_height;
        }
    }

    shader_id = Shader_compile(IDR_SHADER_TEXT_VERT, IDR_SHADER_TEXT_FRAG);

    glUseProgram(shader_id);
    u_screen_size = glGetUniformLocation(shader_id, "u_screen_size");
    u_text_rgba = glGetUniformLocation(shader_id, "u_text_rgba");
    u_glyphs = glGetUniformLocation(shader_id, "u_glyphs");
    glUniform1i(glGetUniformLocation(shader_id, "u_atlas"), 0);

    glGenVertexArrays(1, &VAO);

    build_kerning_table();
}

void UI_text_clean_up(void)
{
    glDeleteProgram(shader_id);
    glDeleteVertexArrays(1, &VAO);
    glDeleteTextures(1, &texture);
    glDeleteTextures(1, &texture_2x);
}
#pragma endregion

#pragma region Texts and images
void UI_text_render(const char* text, float x, float y, const float rgba[4])
{
    UI_text_render_trim(text, x, y, rgba, 0.0f);
}

void UI_text_render_mono(const char* text, float x, float y, const float rgba[4])
{
    char line[MONO_TEXT_SIZE];
    snprintf(line, sizeof(line), UI_TEXT_FONT_MONO "%s", text);
    UI_text_render(line, x, y, rgba);
}

void UI_text_render_trim(const char* text, float x, float y, const float rgba[4], float text_trim_width)
{
    if (text == NULL || *text == '\0')
    {
        return;
    }

    bool dim_color = false;
    bool change_dim = false;
    int glyph_count = 0;

    // Text that fits isn't trimmed, so its last glyphs don't need room for the ellipsis
    if (text_trim_width > 0.0f && UI_text_width(text) <= text_trim_width)
    {
        text_trim_width = 0.0f;
    }

    uint8_t prev_c = 0;
    uint8_t c = 0;
    bool trimmed = false;
    const float start_x = x;
    // The end of the last glyph, before the spaces that follow it
    float glyphs_end_x = x;
    for (const char* p = text; !trimmed; prev_c = c)
    {
        p += Code_page_read_character(p, &c);
        if (c == 0)
        {
            break;
        }

        if (c == '\n')
        {
            x = start_x;
            glyphs_end_x = x;
            y += font_line_height[current_font];
            continue;
        }

        if (select_font(c))
        {
            continue;
        }

        if (c == UI_TEXT_DIM[0])
        {
            change_dim = true;
        }

        if (c == ' ')
        {
            x += font_space_width[current_font];
            continue;
        }

        if (!change_dim)
        {
            const UI_TextGlyph* g = &glyphs[current_font][c];
            if (g->width == 0)
            {
                continue;
            }

            // The glyph is drawn if there is still room for the ellipsis after it, otherwise the ellipsis follows the last glyph
            const float ellipsis_advance = glyphs[current_font][0x85].x_advance;
            if (text_trim_width > 0.0f && x + (current_font < UI_TEXT_FONT_LETTERS_COUNT ? kerning_table[current_font][prev_c][c] : 0.0f) + g->x_advance + ellipsis_advance - start_x > text_trim_width)
            {
                c = 0x85;
                g = &glyphs[current_font][c];
                x = glyphs_end_x;
                trimmed = true;
            }

            if (current_font < UI_TEXT_FONT_LETTERS_COUNT)
            {
                x += kerning_table[current_font][prev_c][c];
            }

            float x0;
            float y0;
            float width = g->width;
            float height = g->height;
            const GlyphUV* uv = &glyph_uv[current_font][c];

            if (UI_scale != 1.0f && current_font < UI_TEXT_FONT_LETTERS_COUNT)
            {
                // Only the baseline goes to a whole pixel: rounding the x of each glyph would make uneven gaps between them
                const Texture_Glyph* g_2x = &texture_glyphs_2x[current_font][c];
                x0 = x + g_2x->x_offset / TEXTURE_2X_PIXELS;
                y0 = UI_to_pixels(y + font_baseline[current_font]) / UI_scale + g_2x->y_offset / TEXTURE_2X_PIXELS;
                width = g_2x->width / TEXTURE_2X_PIXELS;
                height = g_2x->height / TEXTURE_2X_PIXELS;
                uv = &glyph_uv_2x[current_font][c];
            }
            else
            {
                x0 = UI_to_pixels(x + g->x_offset) / UI_scale;
                y0 = UI_to_pixels(y + g->y_offset + (current_font == UI_TEXT_FONT_ID_SMALL ? 2.0f : 0.0f)) / UI_scale;
            }

            quads[glyph_count++] = (GlyphQuad){ x0, y0, x0 + width, y0 + height, *uv };

            x += g->x_advance;
            glyphs_end_x = x;
        }

        if (change_dim || glyph_count == GLYPHS_MAX)
        {
            begin_render(dim_color ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : rgba);
            draw_quads(glyph_count);
            glyph_count = 0;
            if (change_dim)
            {
                change_dim = false;
                dim_color = !dim_color;
            }
        }
    }

    if (glyph_count > 0)
    {
        begin_render(dim_color ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : rgba);
        draw_quads(glyph_count);
    }

    current_font = UI_TEXT_FONT_ID_NORMAL;
}

void UI_text_render_image(float src_x, float src_y, float width, float height, float x, float y, const float rgba[4])
{
    const float s0 = src_x / texture_width;
    const float s1 = (src_x + width) / texture_width;
    const float t0 = src_y / texture_height;
    const float t1 = (src_y + height) / texture_height;
    x = UI_to_pixels(x) / UI_scale;
    y = UI_to_pixels(y) / UI_scale;

    quads[0] = (GlyphQuad){ x, y, x + width, y + height, { s0, t0, s1, t1 } };

    begin_render(rgba);
    draw_quads(1);
}

void UI_text_render_texture(unsigned int texture_id, float x, float y, float width, float height, const float rgba[4])
{
    const float x1 = UI_to_pixels(x + width) / UI_scale;
    const float y1 = UI_to_pixels(y + height) / UI_scale;
    x = UI_to_pixels(x) / UI_scale;
    y = UI_to_pixels(y) / UI_scale;

    quads[0] = (GlyphQuad){ x, y, x1, y1, { 0.0f, 0.0f, 1.0f, 1.0f } };

    begin_render(rgba);
    glBindTexture(GL_TEXTURE_2D, texture_id);
    draw_quads(1);
}
#pragma endregion

#pragma region Sizes of a text
float UI_text_line_height(void)
{
    return font_line_height[current_font];
}

float UI_text_width(const char* text)
{
    return (float)UI_text_width_count(text, (uint16_t)-1, (uint16_t)-1);
}

float UI_text_height(const char* text)
{
    return UI_text_line_height() * (string_count_char_occurrences(text, '\n') + ((text[strlen(text) - 1] == '\n' ? 0 : 1)));
}

uint16_t UI_text_width_count(const char* text, uint16_t count, uint16_t length)
{
    if (text == NULL || *text == '\0')
    {
        return 0;
    }

    const UI_TextFont previous_font = current_font;

    int max_length = 0;
    int text_length = 0;
    uint8_t prev_c = 0;
    uint8_t c = 0;
    const char* p = text;
    for (; *p != '\0' && p - text < count; prev_c = c)
    {
        if (text_length >= length)
        {
            break;
        }

        p += Code_page_read_character(p, &c);

        if (c == '\n')
        {
            if (text_length > max_length)
            {
                max_length = text_length;
            }
            text_length = 0;
            continue;
        }

        if (select_font(c))
        {
            continue;
        }

        if (c == ' ')
        {
            text_length += (int)font_space_width[current_font];
            continue;
        }

        if (glyphs[current_font][c].width == 0)
        {
            continue;
        }

        if (current_font < UI_TEXT_FONT_LETTERS_COUNT)
        {
            text_length += kerning_table[current_font][prev_c][c];
        }
        text_length += (int)glyphs[current_font][c].x_advance;
    }

    current_font = previous_font;

    return (uint16_t)(length == (uint16_t)-1 ? (text_length > max_length ? text_length : max_length) : p - text);
}

bool UI_text_is_valid_char(uint32_t c)
{
    return (c < 0x7f || c >= 0xa0) && UI_text_glyphs_large[(uint8_t)Code_page_unicode_to_cp1252(c)].x_advance != 0.0f;
}

void UI_text_set_font(const char* font)
{
    select_font((uint8_t)font[0]);
}
#pragma endregion
