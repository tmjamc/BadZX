#include "ui_pictures.h"

#include <stdio.h>
#include <math.h>
#include "glad/gl.h"
#include "ula.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_rect.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define TEXT_SIZE            32
#define DIMMED_PICTURE_COLOR (float[]){ 0.5f, 0.5f, 0.5f, 1.0f }
#define PICTURE_COLOR        (float[]){ 1.0f, 1.0f, 1.0f, 1.0f }

// The texture drawn longest ago is replaced
static GLuint get_texture(UI_Pictures* pictures, uint32_t key, int version, const uint8_t* screen)
{
    UI_PictureTexture* textures = pictures->textures;
    UI_PictureTexture* texture = &textures[0];
    pictures->render_count++;

    for (int i = 0; i < UI_PICTURES_COUNT; i++)
    {
        if (textures[i].used && textures[i].key == key && textures[i].version == version)
        {
            textures[i].last_render = pictures->render_count;
            return textures[i].id;
        }

        if (textures[i].last_render < texture->last_render)
        {
            texture = &textures[i];
        }
    }

    static uint32_t pixels[ULA_SCREEN_WIDTH * ULA_SCREEN_HEIGHT];
    ULA_draw_screen(screen, pixels);

    glActiveTexture(GL_TEXTURE0);
    if (texture->id == 0)
    {
        glGenTextures(1, &texture->id);
    }
    glBindTexture(GL_TEXTURE_2D, texture->id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, ULA_SCREEN_WIDTH, ULA_SCREEN_HEIGHT, 0, GL_BGRA, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);

    texture->used = true;
    texture->version = version;
    texture->key = key;
    texture->last_render = pictures->render_count;
    return texture->id;
}

void UI_picture_render(UI_Pictures* pictures, uint32_t key, int version, const uint8_t* screen, int offset, const char* time, float x, float y)
{
    if (screen != NULL)
    {
        UI_text_render_texture(get_texture(pictures, key, version, screen), x, y, UI_PICTURE_WIDTH, UI_PICTURE_HEIGHT, offset > 0 ? DIMMED_PICTURE_COLOR : PICTURE_COLOR);
    }
    else
    {
        UI_picture_render_empty(x, y);
    }

    if (offset == 0)
    {
        UI_rect_render(x - UI_PICTURE_BORDER, y - UI_PICTURE_BORDER, UI_PICTURE_WIDTH + UI_PICTURE_BORDER * 2.0f, UI_PICTURE_HEIGHT + UI_PICTURE_BORDER * 2.0f, UI_PICTURE_BORDER, 0.0f, UI_PICTURE_BORDER,
            UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->LIST_SELECTED_MARK_COLOR, false);
    }

    char text[TEXT_SIZE];
    snprintf(text, sizeof(text), UI_TEXT_FONT_SMALL "%s", time);
    UI_text_render(text, x + roundf((UI_PICTURE_WIDTH - UI_text_width(text)) / 2.0f), y + UI_PICTURE_HEIGHT + UI_PICTURE_BORDER, offset == 0 ? UI_theme_current->CONTROLS_HOVER_TEXT_COLOR : UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

void UI_picture_render_empty(float x, float y)
{
    UI_rect_fill(x, y, UI_PICTURE_WIDTH, UI_PICTURE_HEIGHT, 0.0f, UI_theme_current->CONTROLS_BACKGROUND_COLOR);
}

void UI_pictures_clean_up(UI_Pictures* pictures)
{
    for (int i = 0; i < UI_PICTURES_COUNT; i++)
    {
        glDeleteTextures(1, &pictures->textures[i].id);
    }

    *pictures = (UI_Pictures){ 0 };
}
