#include "textures.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

GLuint Texture_create(GLint min_filter, GLint mag_filter)
{
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filter);

    return id;
}

void Texture_load_picture(GLuint* id, int width, int height, GLenum format, const void* pixels)
{
    glActiveTexture(GL_TEXTURE0);
    if (*id == 0)
    {
        *id = Texture_create(GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR);
    }

    glBindTexture(GL_TEXTURE_2D, *id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, format, GL_UNSIGNED_BYTE, pixels);
    glGenerateMipmap(GL_TEXTURE_2D);
}
