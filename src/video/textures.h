#ifndef TEXTURES_H
#define TEXTURES_H

#include "glad/gl.h"

// An empty texture, bound to the active unit. The edges aren't repeated
GLuint Texture_create(GLint min_filter, GLint mag_filter);
// A picture that is drawn smaller than it is, with 4 bytes per pixel and without transparency. The texture is created the first time (0)
void Texture_load_picture(GLuint* id, int width, int height, GLenum format, const void* pixels);

#endif
