#include "ui_window_sound_manager.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "glad/gl.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_list.h"
#include "ui_text.h"
#include "ui_slider.h"
#include "ui_button.h"
#include "ui_rect.h"
#include "ui_line.h"
#include "audio.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define LABEL_WIDTH            90.0f
#define VOLUME_VALUE_WIDTH     48.0f
#define WAVE_PADDING           4.0f
#define WAVE_MAX_COLUMNS       4096
#define WAVE_SAMPLES_PER_POINT 4
#define WAVE_MAX_POINTS        (AUDIO_WAVE_SIZE / WAVE_SAMPLES_PER_POINT)
#define WAVE_SMOOTH_PASSES     1
#define WAVE_SMOOTH_RADIUS     3

static const char* const WAVE_LABELS[AUDIO_WAVE_COUNT] = { "Beeper:", "AY A:", "AY B:", "AY C:", "Tape:" };
static const int WAVE_MAX_AMPLITUDES[AUDIO_WAVE_COUNT] = { BEEPER_MAX_AMPLITUDE, AY_MAX_AMPLITUDE, AY_MAX_AMPLITUDE, AY_MAX_AMPLITUDE, TAPE_MAX_AMPLITUDE };

static UI_Slider beeper_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };
static UI_Slider ay_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };
static UI_Slider tape_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };
static UI_Slider disk_drive_slider = { 0.0f, 0.0f, 0.0f, 100.0f, 0.0f };

static void on_close(void)
{
    Settings_current.windows.sound_manager_pinned = (UI_window_sound_manager.flags & UI_WINDOW_PINNED) != 0;
    Settings_current.windows.sound_manager_left = (int)UI_window_sound_manager.x;
    Settings_current.windows.sound_manager_top = (int)UI_window_sound_manager.y;
    Settings_current.windows.sound_manager_width = (int)UI_window_sound_manager.width;
}

static void button_ay_stereo_mode_dec_click(void)
{
    if (Settings_current.sound.ay_stereo_mode == SETTINGS_AY_STEREO_MODE_ACB)
    {
        Settings_current.sound.ay_stereo_mode = SETTINGS_AY_STEREO_MODE_MONO;
    }
    else
    {
        Settings_current.sound.ay_stereo_mode--;
    }
}

static void button_ay_stereo_mode_inc_click(void)
{
    if (Settings_current.sound.ay_stereo_mode == SETTINGS_AY_STEREO_MODE_MONO)
    {
        Settings_current.sound.ay_stereo_mode = SETTINGS_AY_STEREO_MODE_ACB;
    }
    else
    {
        Settings_current.sound.ay_stereo_mode++;
    }
}

static void button_speaker_click(void)
{
    Settings_current.sound.speaker = Settings_current.sound.speaker == SETTINGS_SPEAKER_OFF ? SETTINGS_SPEAKER_TV : SETTINGS_SPEAKER_OFF;
}

// Renders a label and an option with left/right arrow buttons to change it
static void render_option(const UI_Window* window, const char* label, const char* text, void(*dec_click)(void), void(*inc_click)(void), float x, float* y)
{
    UI_text_render(label, x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += LABEL_WIDTH;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_LEFT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, dec_click}, &x, y);

    UI_text_render(text, x + roundf((54.0f - UI_text_length(text)) / 2.0f), *y, UI_theme_current->CONTROLS_TEXT_COLOR);

    x += 54.0f;
    UI_button_render(window, &(UI_Button){UI_TEXT_ICON_RIGHT_ARROW, UI_theme_current->TOOL_BUTTON_SIZE, UI_theme_current->TOOL_BUTTON_SIZE, 0, inc_click}, &x, y);

    *y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;
}

// Renders a label, a slider that fills the window width and its value. Returns the volume in percent.
static int render_volume(const UI_Window* window, const char* label, UI_Slider* slider, float x, float* y)
{
    const float right_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_text_render(label, x, *y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);

    x += LABEL_WIDTH;
    slider->width = right_x - VOLUME_VALUE_WIDTH - x;
    slider->height = UI_theme_current->TOOL_BUTTON_SIZE;
    UI_slider_render(window, slider, &x, y);

    const int volume = (int)roundf(slider->value);

    char buffer[5];
    snprintf(buffer, sizeof(buffer), "%d%%", volume);
    UI_text_render(buffer, right_x - UI_text_length(buffer), *y, UI_theme_current->CONTROLS_TEXT_COLOR);

    *y += UI_theme_current->TOOL_BUTTON_SIZE + UI_theme_current->CONTROLS_MARGIN;

    return volume;
}

// Low-pass filter that rounds the square waves and turns the noise into a readable wave. The samples are averaged in groups
// first, as there are more than the window can show. Then three passes of a moving average are close to a gaussian filter.
// The points outside the frame are taken as equal to the first and last ones. Returns the number of points in the output.
static int smooth_wave(const int16_t* samples, int sample_count, float* output)
{
    static float input[WAVE_MAX_POINTS];

    const int count = sample_count / WAVE_SAMPLES_PER_POINT;
    if (count == 0)
    {
        return 0;
    }

    for (int i = 0; i < count; i++)
    {
        int sum = 0;
        for (int j = 0; j < WAVE_SAMPLES_PER_POINT; j++)
        {
            sum += samples[i * WAVE_SAMPLES_PER_POINT + j];
        }
        output[i] = (float)sum / WAVE_SAMPLES_PER_POINT;
    }

    for (int pass = 0; pass < WAVE_SMOOTH_PASSES; pass++)
    {
        memcpy(input, output, count * sizeof(float));

        float sum = input[0] * WAVE_SMOOTH_RADIUS;
        for (int i = 0; i <= WAVE_SMOOTH_RADIUS; i++)
        {
            sum += input[min(i, count - 1)];
        }

        for (int i = 0; i < count; i++)
        {
            output[i] = sum / (WAVE_SMOOTH_RADIUS * 2 + 1);
            sum += input[min(i + WAVE_SMOOTH_RADIUS + 1, count - 1)] - input[max(i - WAVE_SMOOTH_RADIUS, 0)];
        }
    }

    return count;
}

// Draws the wave like an oscilloscope: it shows half a frame starting at a rising edge, so steady tones don't jump around.
// The wave is centered between its lowest and highest levels, so silence (or any constant level) is a line through the middle.
static void render_wave(const int16_t* samples, int max_amplitude, float x, float y, int width, int height)
{
    static float wave[WAVE_MAX_POINTS];
    static float lines[WAVE_MAX_COLUMNS][4];

    const int count = smooth_wave(samples, Audio_wave_sample_count, wave);
    const int visible_count = count / 2;
    const int columns = min(width, WAVE_MAX_COLUMNS);
    if (visible_count == 0 || columns < 2 || height <= 0)
    {
        return;
    }

    float low = wave[0];
    float high = wave[0];
    for (int i = 1; i < count; i++)
    {
        low = min(low, wave[i]);
        high = max(high, wave[i]);
    }

    // The exact crossing is between two points
    const float middle_level = (low + high) / 2.0f;
    float start = 0.0f;
    for (int i = 1; i <= visible_count; i++)
    {
        if (wave[i - 1] <= middle_level && wave[i] > middle_level)
        {
            start = (float)(i - 1) + (middle_level - wave[i - 1]) / (wave[i] - wave[i - 1]);
            break;
        }
    }

    const float middle_y = y + floorf((float)height / 2.0f) + 0.5f;
    const float scale = (float)(height - 1) / (float)max_amplitude;
    const float step = (float)(visible_count - 1) / (float)(columns - 1);
    float previous_y = 0.0f;
    for (int column = 0; column < columns; column++)
    {
        const float position = start + (float)column * step;
        const int index = min((int)position, count - 1);
        const float level = wave[index] + (wave[min(index + 1, count - 1)] - wave[index]) * (position - (float)index);
        const float column_y = middle_y - (level - middle_level) * scale;
        if (column > 0)
        {
            float* line = lines[column - 1];
            line[0] = x + (float)column - 0.5f;
            line[1] = previous_y;
            line[2] = x + (float)column + 0.5f;
            line[3] = column_y;
        }
        previous_y = column_y;
    }

    glEnable(GL_LINE_SMOOTH);
    UI_line_render_batch(&lines[0][0], columns - 1, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
    glDisable(GL_LINE_SMOOTH);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    float x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    #pragma region volumes
    Settings_current.sound.beeper_volume = render_volume(window, "Beeper:", &beeper_slider, x, &y);
    Settings_current.sound.ay_volume = render_volume(window, "AY-3-8912:", &ay_slider, x, &y);
    Settings_current.sound.tape_volume = render_volume(window, "Tape:", &tape_slider, x, &y);
    Settings_current.sound.disk_drive_volume = render_volume(window, "Disk drive:", &disk_drive_slider, x, &y);
    #pragma endregion

    #pragma region ay stereo mode
    const Settings_AyStereoMode mode = Settings_current.sound.ay_stereo_mode;
    render_option(window, "AY stereo:", mode == SETTINGS_AY_STEREO_MODE_ACB ? "ACB" : (mode == SETTINGS_AY_STEREO_MODE_ABC ? "ABC" : "mono"), button_ay_stereo_mode_dec_click, button_ay_stereo_mode_inc_click, x, &y);
    #pragma endregion

    #pragma region speaker
    render_option(window, "Speaker:", Settings_current.sound.speaker == SETTINGS_SPEAKER_TV ? "TV" : "off", button_speaker_click, button_speaker_click, x, &y);
    #pragma endregion

    #pragma region waves
    const float wave_x = x + LABEL_WIDTH;
    const float wave_width = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - wave_x;
    const float waves_height = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - y;
    const float wave_height = floorf((waves_height - UI_theme_current->CONTROLS_MARGIN * (AUDIO_WAVE_COUNT - 1)) / AUDIO_WAVE_COUNT);

    for (int i = 0; i < AUDIO_WAVE_COUNT; i++)
    {
        UI_text_render(WAVE_LABELS[i], x, y + roundf((wave_height - UI_theme_current->TOOL_BUTTON_SIZE) / 2.0f), UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_rect_render(wave_x, y, wave_width, wave_height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, UI_theme_current->CONTROLS_BORDER_COLOR, false);
        render_wave(Audio_waves[i], WAVE_MAX_AMPLITUDES[i], wave_x + WAVE_PADDING, y + WAVE_PADDING, (int)(wave_width - WAVE_PADDING * 2.0f), (int)(wave_height - WAVE_PADDING * 2.0f));
        y += wave_height + UI_theme_current->CONTROLS_MARGIN;
    }
    #pragma endregion
}

UI_Window UI_window_sound_manager =
{
    "Sound manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 632.0f, 0.0f, 632.0f
};

void UI_window_sound_manager_open(void)
{
    UI_window_sound_manager.flags |= (Settings_current.windows.sound_manager_pinned ? UI_WINDOW_PINNED : 0);
    UI_window_sound_manager.x = (float)Settings_current.windows.sound_manager_left;
    UI_window_sound_manager.y = (float)Settings_current.windows.sound_manager_top;
    UI_window_sound_manager.width = max(UI_window_sound_manager.min_width, (float)Settings_current.windows.sound_manager_width);
    UI_window_sound_manager.height = UI_window_sound_manager.min_height;

    if (UI_window_sound_manager.x == 0.0f && UI_window_sound_manager.y == 0.0f)
    {
        UI_window_sound_manager.x = UI_viewport_width - UI_window_sound_manager.width - 10.0f;
        UI_window_sound_manager.y = 10.0f;
    }

    if (UI_window_sound_manager.width == 0.0f)
    {
        UI_window_sound_manager.width = 400.0f;
    }

    beeper_slider.value = (float)Settings_current.sound.beeper_volume;
    ay_slider.value = (float)Settings_current.sound.ay_volume;
    tape_slider.value = (float)Settings_current.sound.tape_volume;
    disk_drive_slider.value = (float)Settings_current.sound.disk_drive_volume;

    UI_window_open(&UI_window_sound_manager);
}