#ifndef UI_UNIFORM_H
#define UI_UNIFORM_H

#include <stdbool.h>
#include <string.h>
#include "glad/gl.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "settings.h"

// Shader uniforms shared by the UI renderers. Each renderer keeps its own cached values, so a uniform is only sent when
// it changes. The program of the uniform must be in use.

// Sends the size of the viewport. Always sent while the UI is detached, as it's drawn in two contexts.
static inline void ui_uniform_set_resolution(GLint location, float cache[2])
{
    const float width = UI_viewport_width;
    const float height = UI_viewport_height;
    if (Settings_current.windows.ui_detached || width != cache[0] || height != cache[1])
    {
        glUniform2f(location, width, height);
        cache[0] = width;
        cache[1] = height;
    }
}

// Sends a color with its alpha multiplied by UI_theme_alpha.
static inline void ui_uniform_set_color(GLint location, float cache[4], const float rgba[4])
{
    const float color[4] = { rgba[0], rgba[1], rgba[2], rgba[3] * UI_theme_alpha };
    if (memcmp(cache, color, sizeof(color)) != 0)
    {
        glUniform4fv(location, 1, color);
        memcpy(cache, color, sizeof(color));
    }
}

#endif
