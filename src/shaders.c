#include "shaders.h"

#include <stdlib.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static void get_shader_source_from_resource(const int resource_id, char** buffer)
{
    (*buffer) = NULL;

    HMODULE hModule = GetModuleHandle(NULL);

    HRSRC hRes = FindResource(hModule, MAKEINTRESOURCE(resource_id), TEXT("SHADER"));
    if (hRes == NULL)
    {
        MessageBoxA(NULL, "Failed to find resource", NULL, MB_OK | MB_ICONERROR);
        return;
    }

    HGLOBAL hGlob = LoadResource(hModule, hRes);
    if (hGlob == NULL)
    {
        MessageBoxA(NULL, "Failed to load resource", NULL, MB_OK | MB_ICONERROR);
        return;
    }

    DWORD size = SizeofResource(hModule, hRes);

    (*buffer) = malloc(size + 1);
    memcpy((*buffer), (char*)(LockResource(hGlob)), size);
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
            MessageBoxA(NULL, buffer, NULL, MB_OK | MB_ICONERROR);
        }
    }
    else
    {
        glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
        if (!success)
        {
            glGetShaderInfoLog(shader, 1024, NULL, info_log);
            snprintf(buffer, sizeof(buffer), "ERROR::SHADER_COMPILATION_ERROR of type: %s\n%s\n -- --------------------------------------------------- -- ", type, info_log);
            MessageBoxA(NULL, buffer, NULL, MB_OK | MB_ICONERROR);
        }
    }
}

GLuint Shader_compile(const int vertex_resource_id, const int fragment_resource_id)
{
    // Vertex shader
    GLuint vertex = glCreateShader(GL_VERTEX_SHADER);
    GLchar* vertex_source;
    get_shader_source_from_resource(vertex_resource_id, &vertex_source);
    glShaderSource(vertex, 1, (const GLchar* const*)&vertex_source, NULL);
    glCompileShader(vertex);
    check_compile_errors(vertex, "VERTEX");
    free(vertex_source);

    // Fragment shader
    GLuint fragment = glCreateShader(GL_FRAGMENT_SHADER);
    GLchar* fragment_source;
    get_shader_source_from_resource(fragment_resource_id, &fragment_source);
    glShaderSource(fragment, 1, (const GLchar* const*)&fragment_source, NULL);
    glCompileShader(fragment);
    check_compile_errors(fragment, "FRAGMENT");
    free(fragment_source);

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
