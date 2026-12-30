#include "ui_game_pictures.h"

#include <stdlib.h>
#include "glad/gl.h"
#include "compiler.h"
#include "ula.h"
#include "ui_text.h"
#include "ui_theme.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PICTURE_MAX_WIDTH 134.0f // An image can have the border of the Spectrum, or other proportions

typedef struct
{
    GLuint id;
    int width; // 0 if there is no picture
    int height;
} Texture;

static Texture textures[GAME_SCREEN_COUNT];
static int textures_version;

static void update_texture(Texture* texture, const Game_Picture* picture)
{
    static uint32_t screen_pixels[ULA_SCREEN_WIDTH * ULA_SCREEN_HEIGHT];

    texture->width = 0;
    texture->height = 0;
    if (picture->data == NULL)
    {
        return;
    }

    const bool is_screen = picture->length == GAME_LOOKUP_SCREEN_LENGTH;
    uint8_t* image = NULL;
    int width = ULA_SCREEN_WIDTH;
    int height = ULA_SCREEN_HEIGHT;
    if (is_screen)
    {
        ULA_draw_screen(picture->data, screen_pixels);
    }
    else if ((image = UI_text_decode_image(picture->data, picture->length, &width, &height)) == NULL)
    {
        return;
    }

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
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, is_screen ? GL_BGRA : GL_RGBA, GL_UNSIGNED_BYTE, is_screen ? (const void*)screen_pixels : image);
    glGenerateMipmap(GL_TEXTURE_2D);
    free(image);

    texture->width = width;
    texture->height = height;
}

float UI_game_pictures_render(const Game_Lookup* lookup, float right_x, float y)
{
    if (textures_version != lookup->screens_version)
    {
        textures_version = lookup->screens_version;
        for (int i = 0; i < GAME_SCREEN_COUNT; i++)
        {
            update_texture(&textures[i], &lookup->screens[i]);
        }
    }

    float x = right_x;
    for (int i = GAME_SCREEN_COUNT - 1; i >= 0; i--)
    {
        const Texture* texture = &textures[i];
        if (texture->width == 0)
        {
            continue;
        }

        const float scale = min(PICTURE_MAX_WIDTH / (float)texture->width, UI_GAME_PICTURE_HEIGHT / (float)texture->height);
        const float width = (float)texture->width * scale;
        const float height = (float)texture->height * scale;
        UI_text_render_texture(texture->id, x - width, y + (UI_GAME_PICTURE_HEIGHT - height) / 2.0f, width, height, UI_THEME_COLOR_WHITE);
        x -= width + UI_theme_current->CONTROLS_MARGIN;
    }
    return right_x - x;
}

void UI_game_pictures_clean_up(void)
{
    for (int i = 0; i < GAME_SCREEN_COUNT; i++)
    {
        glDeleteTextures(1, &textures[i].id);
        textures[i] = (Texture){ 0 };
    }
}
