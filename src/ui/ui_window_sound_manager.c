#include "ui_window_sound_manager.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "glad/gl.h"
#include "settings.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_sound_options.h"
#include "ui_rect.h"
#include "ui_line.h"
#include "audio.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WAVE_PADDING           2.0f
#define WAVE_MAX_COLUMNS       4096
#define WAVE_SAMPLES_PER_POINT 4
#define WAVE_MAX_POINTS        (AUDIO_WAVE_SIZE / WAVE_SAMPLES_PER_POINT)
#define WAVE_SMOOTH_PASSES     1
#define WAVE_SMOOTH_RADIUS     3

static const char* const WAVE_LABELS[AUDIO_WAVE_COUNT] = { "Beeper:", "AY A:", "AY B:", "AY C:", "DAC:" };
static const int WAVE_MAX_AMPLITUDES[AUDIO_WAVE_COUNT] = { BEEPER_MAX_AMPLITUDE, AY_MAX_AMPLITUDE, AY_MAX_AMPLITUDE, AY_MAX_AMPLITUDE, DAC_MAX_AMPLITUDE };

static UI_SoundSliders sliders;

static void on_close(void)
{
    UI_window_save_layout(&UI_window_sound_manager, &Settings_current.windows.sound_manager);
}

static void select_ay_stereo_mode(int index)
{
    Settings_current.sound.ay_stereo_mode = (Settings_AyStereoMode)index;
}

static void turbosound_click(void)
{
    Settings_current.sound.turbosound = !Settings_current.sound.turbosound;
}

static void select_dac(int index)
{
    Settings_current.sound.dac = (Settings_Dac)index;
}

static void select_speaker(int index)
{
    Settings_current.sound.speaker = (Settings_Speaker)index;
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
    UI_line_render_batch(&lines[0][0], columns - 1, UI_theme_current->CHART_LINE_COLOR);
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

    UI_sound_options_render(window, &Settings_current.sound, &sliders, select_ay_stereo_mode, turbosound_click, select_dac, select_speaker, x, &y, window->width - UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f);

    #pragma region waves
    const int wave_count = Settings_current.sound.dac == SETTINGS_DAC_OFF ? AUDIO_WAVE_DAC : AUDIO_WAVE_COUNT; // The one of the DAC is the last
    const float wave_x = x + UI_SOUND_OPTIONS_LABEL_WIDTH;
    const float wave_width = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING - wave_x;
    const float waves_height = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING - y;
    const float wave_height = floorf((waves_height - UI_theme_current->CONTROLS_MARGIN * (float)(wave_count - 1)) / (float)wave_count);

    for (int i = 0; i < wave_count; i++)
    {
        UI_text_render(WAVE_LABELS[i], x, y + roundf((wave_height - UI_theme_current->TOOL_BUTTON_SIZE) / 2.0f), UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
        UI_rect_fill(wave_x, y, wave_width, wave_height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, UI_theme_current->CHART_BACKGROUND_COLOR);
        const bool two_chips = Settings_current.sound.turbosound && i >= AUDIO_WAVE_AY_A && i <= AUDIO_WAVE_AY_C;
        render_wave(Audio_waves[i], two_chips ? AY_MAX_AMPLITUDE * 2 : WAVE_MAX_AMPLITUDES[i], wave_x + WAVE_PADDING, y + WAVE_PADDING, (int)(wave_width - WAVE_PADDING * 2.0f), (int)(wave_height - WAVE_PADDING * 2.0f));
        y += wave_height + UI_theme_current->CONTROLS_MARGIN;
    }
    #pragma endregion
}

UI_Window UI_window_sound_manager =
{
    "Sound manager", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    360.0f, 560.0f, 800.0f, 800.0f
};

void UI_window_sound_manager_open(void)
{
    if (!UI_window_restore_layout(&UI_window_sound_manager, &Settings_current.windows.sound_manager))
    {
        UI_window_sound_manager.x = UI_viewport_width - UI_window_sound_manager.width - 10.0f;
        UI_window_sound_manager.y = 10.0f;
    }

    UI_window_open(&UI_window_sound_manager);
}
