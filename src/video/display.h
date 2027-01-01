#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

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
// The ones of the picture just drawn, in the format of ULA_frame
extern const uint32_t* Display_frame;
extern const uint32_t* Display_previous_frame;

bool Display_init(void);
// The emulation thread only draws, and uses OpenGL, between these two. On macOS the main thread also uses it (window_macos.h)
void Display_lock(void);
void Display_unlock(void);

void Display_in_thread_init(void);
// With frame_in_progress, what the ULA has already drawn of the new frame is over the last one, in grey (stopped in the debugger)
void Display_in_thread_render(bool frame_in_progress);
// A flashing mark over the picture, where the ULA is drawing
void Display_render_beam(void);
// GigaScreen: the part of the picture that is the frame before, 0 if it's off
float Display_get_previous_frame_weight(void);
// The pixels of the window in each pixel of the Spectrum
float Display_get_pixel_size(void);
// The picture just drawn, without the black bars: 3 bytes per pixel (RGB), from the bottom row. The caller frees it. NULL if there is none
uint8_t* Display_read_screen(int* width, int* height);
void Display_start_ui_window(const float* background_color);
void Display_show_ui_window(void);
bool Display_show_main_window(bool wait);
void Display_in_thread_clean_up(void);
void Display_set_viewport(float width, float height);
void Display_set_swap_interval(int interval);
void Display_set_shader(int resource_id);
void Display_set_full_screen(bool full_screen);

#endif
