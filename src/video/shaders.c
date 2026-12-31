#include "shaders.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "compiler.h"
#include "file.h"
#include "ui_window_error.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void get_shader_source_from_resource(const int resource_id, char** buffer)
{
    (*buffer) = NULL;

    size_t size;
    const uint8_t* data = File_get_resource(resource_id, "SHADER", &size);
    if (data == NULL)
    {
        UI_window_error_show("Failed to load resource");
        return;
    }

    (*buffer) = malloc(size + 1);
    if ((*buffer) == NULL)
    {
        return;
    }

    memcpy((*buffer), data, size);
    (*buffer)[size] = '\0';
}

static void check_compile_errors(GLuint shader, const char* type)
{
    GLint success;
    GLchar info_log[1024];
    char buffer[1024];
    if (_strcmpi(type, "PROGRAM") == 0)
    {
        glGetProgramiv(shader, GL_LINK_STATUS, &success);
        if (!success)
        {
            glGetProgramInfoLog(shader, 1024, NULL, info_log);
            snprintf(buffer, sizeof(buffer), "ERROR::PROGRAM_LINKING_ERROR of type: %s\n%s\n -- --------------------------------------------------- -- ", type, info_log);
            UI_window_error_show(buffer);
        }
    }
    else
    {
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
        if (!success)
        {
            glGetShaderInfoLog(shader, 1024, NULL, info_log);
            snprintf(buffer, sizeof(buffer), "ERROR::SHADER_COMPILATION_ERROR of type: %s\n%s\n -- --------------------------------------------------- -- ", type, info_log);
            UI_window_error_show(buffer);
        }
    }
}

static GLuint compile(GLenum type, int resource_id, const char* name)
{
    const GLuint shader = glCreateShader(type);
    GLchar* source;
    get_shader_source_from_resource(resource_id, &source);
    glShaderSource(shader, 1, (const GLchar* const*)&source, NULL);
    glCompileShader(shader);
    check_compile_errors(shader, name);
    free(source);
    return shader;
}

GLuint Shader_compile(const int vertex_resource_id, const int fragment_resource_id)
{
    const GLuint vertex = compile(GL_VERTEX_SHADER, vertex_resource_id, "VERTEX");
    const GLuint fragment = compile(GL_FRAGMENT_SHADER, fragment_resource_id, "FRAGMENT");

    // Shader Program
    GLuint shader_id = glCreateProgram();
    glAttachShader(shader_id, vertex);
    glAttachShader(shader_id, fragment);
    glLinkProgram(shader_id);
    check_compile_errors(shader_id, "PROGRAM");

    // Delete the shaders as they're linked into our program now and they are no longer necessary
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    return shader_id;
}
