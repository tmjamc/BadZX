#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdbool.h>

typedef enum
{
    DISPLAY_SHADER_ID_SHARP               = 1000,
    DISPLAY_SHADER_ID_BILINEAR            = 1010,
    DISPLAY_SHADER_ID_CRT_MONITOR_RGB     = 1020,
    DISPLAY_SHADER_ID_CRT_MONITOR_S_VIDEO = 1030,
    DISPLAY_SHADER_ID_CRT_TV_COMPOSITE    = 1040,
    DISPLAY_SHADER_ID_CRT_TV_RF           = 1050
} Display_ShaderId;

extern float Display_viewport_width;
extern float Display_viewport_height;

bool Display_init(void);
void Display_clean_up(void);
void Display_in_thread_init(void);
void Display_in_thread_render(void);
void Display_in_thread_clean_up(void);
void Display_set_viewport(float width, float height);
void Display_set_shader(int resource_id);
void Display_set_full_screen(bool full_screen);
void Display_set_main_gl_context(void);
void Display_set_ui_gl_context(void);

#endif
