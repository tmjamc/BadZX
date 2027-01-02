#include "display.h"

#include <stddef.h>
#include <stdlib.h>
#include <math.h>
#include "app.h"
#include "ui_main.h"
#include "shaders.h"
#include "textures.h"
#include "glad/gl.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "settings.h"
#include "ula.h"
#include "models.h"
#include "resources.h"
#include "platform.h"
#include "measure.h"
#include "compiler.h"
#ifdef __APPLE__
#include "window_macos.h"
#endif

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define ATTRIB_POSITION     0
#define ATTRIB_UV           1
#define INDEX_COUNT         6
#define FRAMES_PER_SECOND   50.0f
#define TEXTURE_WIDTH       ((float)ULA_FRAME_WIDTH)
#define TEXTURE_HEIGHT      ((float)ULA_FRAME_HEIGHT)
#define FULL_TARGET_VERTEX_COUNT 4 // Of jailbars.vert
#define BUS_NOISE_TEXTURE_UNIT  1
#define PREVIOUS_FRAME_TEXTURE_UNIT 2
#define GIGASCREEN_LOW_WEIGHT   (102.0f / 256.0f) // Of the previous frame: 40 %
#define GIGASCREEN_HIGH_WEIGHT  0.5f
#define SUBCARRIER_HZ               4433618.75  // Of the colour in PAL
#define LOCKED_CYCLES_PER_TACT      1.25
#define PIXELS_PER_TACT             2
// Of the picture decoded by the composite and RF filters. With 5 the difference with decoding each pixel of the window is a third of a level
// out of 255
#define SIGNAL_TEXELS_PER_PIXEL     5
// Without a common crystal, the tolerance of the two adds up to some cycles per frame, another number in each machine: a slow drift
#define UNLOCKED_CYCLES_PER_FRAME   0.02
// The mark of the beam: a border of one pixel of the Spectrum around the two of its T-state
#define BEAM_COLOR              0.0f, 1.0f, 0.0f
#define BEAM_FLASH_MILLISECONDS 250 // Half of the period
// What isn't drawn yet is grey: from this one up to 3/8 of the white more, so its black and its white aren't like the ones of the picture
#define UNDRAWN_BLACK           32
#define SUBCARRIER_START            0.5         // Cycles at the left edge of the frame. Its hues are the ones of the emulator CLK.

enum
{
    BOTTOM_LEFT,
    TOP_LEFT,
    BOTTOM_RIGHT,
    TOP_RIGHT,
    VERTEX_COUNT
};

enum
{
    CURRENT_FRAME,
    PREVIOUS_FRAME, // Only used with GigaScreen
    FRAME_COUNT
};

typedef struct
{
    float x;
    float y;
    float u;
    float v;
} Vertex;

// A shader that decodes a PAL signal
typedef struct
{
    GLuint id;
    GLint pixels_per_cycle;
    GLint line_phase;
    GLint frame_phases;
    GLint first_v_signs;
    GLint previous_weight;
} SignalShader;

float Display_viewport_width;
float Display_viewport_height;
const uint32_t* Display_frame = NULL;
const uint32_t* Display_previous_frame = NULL;

static const uint32_t indices[INDEX_COUNT] =
{
    0u, 1u, 3u,
    3u, 2u, 0u
};

static uint32_t frames_in_progress[FRAME_COUNT][ULA_FRAME_SIZE];
static GLuint frame_textures[FRAME_COUNT];
static GLuint prepared_textures[FRAME_COUNT]; // The frames with the mix of GigaScreen and the jailbars, drawn by jailbars_shader_id
static GLuint prepared_framebuffers[FRAME_COUNT];
static GLuint jailbars_shader_id;
static GLint u_jailbars_level;
static GLint u_bus_noise_level;
static GLint u_power_ripple_level;
static GLint u_noise_time;
static GLint u_line_pixels;
static GLint u_mix_weight;
static GLuint signal_texture;              // The picture decoded by the composite or the RF filter, drawn by one of these shaders
static GLuint signal_framebuffer;
static SignalShader composite_signal;
static SignalShader rf_signal;
static GLuint bus_noise_texture;           // The noise of the CPU's bus (ULA_bus_noise), one texel per T-state
static GLuint VAO;
static GLuint VBO;
static GLuint EBO;
static GLuint shader_id;
static int shader_resource_id;
static bool shader_changed = false;
// Set by the window thread too, after the values that changed
static Platform_Atomic viewport_changed;
static Platform_Atomic swap_interval;
static int current_swap_interval = 0;
static int u_time = -1;
static int u_scanlines = -1;

static Vertex vertices[VERTEX_COUNT] =
{
    { -1.0f, -1.0f, 0.0f, 1.0f },
    { -1.0f,  1.0f, 0.0f, 0.0f },
    {  1.0f, -1.0f, 1.0f, 1.0f },
    {  1.0f,  1.0f, 1.0f, 0.0f },
};

static float screen_x;
static float screen_y;
static float screen_width;
static float screen_height;
static int u_viewport_size;

// The detached UI is drawn in a texture with the main context, and the context of its window copies it: the contexts share the textures,
// but not the VAOs and the framebuffers
static GLuint ui_texture = 0;
static GLuint ui_framebuffer = 0;        // Of the main context
static GLuint ui_window_framebuffer = 0; // Of the context of the window
static int ui_texture_width = 0;
static int ui_texture_height = 0;

static void update_shader(void)
{
    if (shader_id != 0)
    {
        glDeleteProgram(shader_id);
    }

    shader_id = Shader_compile(shader_resource_id, shader_resource_id + 1);

    glUseProgram(shader_id);
    glUniform2f(glGetUniformLocation(shader_id, "u_frame_size"), TEXTURE_WIDTH, TEXTURE_HEIGHT);
    u_viewport_size = glGetUniformLocation(shader_id, "u_viewport_size");
    u_time = glGetUniformLocation(shader_id, "u_time");
    u_scanlines = glGetUniformLocation(shader_id, "u_scanlines"); // -1, ignored, in the shaders without scanlines

    Platform_atomic_store(&viewport_changed, true);
}

// Not with fmod: built on a recent Linux, it would need glibc 2.38
static float get_fraction(double value)
{
    return (float)(value - floor(value));
}

// The colour subcarrier in the two last frames, and the part of the previous one in the picture
static void set_signal_uniforms(const SignalShader* shader, float previous_weight)
{
    const Model_Info* model = Model_current;
    const double cycles_per_tact = model->locked_subcarrier ? LOCKED_CYCLES_PER_TACT : SUBCARRIER_HZ / model->cpu_hz;
    // V is inverted on every other line, so with an odd number of lines it starts each frame with the other sign
    const bool odd_lines = ((model->tacts_per_frame / model->tacts_per_line) & 1) != 0;

    glUniform1f(shader->previous_weight, previous_weight);
    glUniform1f(shader->pixels_per_cycle, (float)(PIXELS_PER_TACT / cycles_per_tact));
    glUniform1f(shader->line_phase, get_fraction(cycles_per_tact * model->tacts_per_line));

    const int numbers[FRAME_COUNT] = { ULA_frame_number, ULA_previous_frame_number };
    float phases[FRAME_COUNT];
    float v_signs[FRAME_COUNT];
    for (int i = 0; i < FRAME_COUNT; i++)
    {
        const double frame_cycles = model->locked_subcarrier ? 0.0 : numbers[i] * UNLOCKED_CYCLES_PER_FRAME;
        phases[i] = get_fraction(SUBCARRIER_START + frame_cycles);
        v_signs[i] = odd_lines && (numbers[i] & 1) != 0 ? -1.0f : 1.0f;
    }
    glUniform2f(shader->frame_phases, phases[CURRENT_FRAME], phases[PREVIOUS_FRAME]);
    glUniform2f(shader->first_v_signs, v_signs[CURRENT_FRAME], v_signs[PREVIOUS_FRAME]);
}

static void update_screen_quad(void)
{
    const float clip_width = (float)(ULA_FRAME_BORDER - Settings_current.display.horizontal_border_size) / TEXTURE_WIDTH;
    const float clip_height = (float)(ULA_FRAME_BORDER - Settings_current.display.vertical_border_size) / TEXTURE_HEIGHT;

    const float visible_width = TEXTURE_WIDTH - TEXTURE_WIDTH * clip_width * 2.0f;
    const float visible_height = TEXTURE_HEIGHT - TEXTURE_HEIGHT * clip_height * 2.0f;

    float calc_width;
    float calc_height;

    if (Display_viewport_width / visible_width > Display_viewport_height / visible_height)
    {
        calc_height = Display_viewport_height;
        calc_width = (Display_viewport_height * visible_width) / visible_height;
        screen_x = (Display_viewport_width - calc_width) / 2.0f;
        screen_y = 0.0f;
    }
    else
    {
        calc_height = (Display_viewport_width * visible_height) / visible_width;
        calc_width = Display_viewport_width;
        screen_y = (Display_viewport_height - calc_height) / 2.0f;
        screen_x = 0.0f;
    }

    screen_width = calc_width;
    screen_height = calc_height;

    const float x_left = screen_x * 2.0f / Display_viewport_width - 1.0f;
    const float x_right = (screen_x + calc_width) * 2.0f / Display_viewport_width - 1.0f;
    const float y_bottom = screen_y * 2.0f / Display_viewport_height - 1.0f;
    const float y_top = (screen_y + calc_height) * 2.0f / Display_viewport_height - 1.0f;

    const float u_left = clip_width;
    const float u_right = 1.0f - clip_width;
    const float v_bottom = 1.0f - clip_height;
    const float v_top = clip_height;

    vertices[BOTTOM_LEFT] = (Vertex){ x_left, y_bottom, u_left, v_bottom };
    vertices[TOP_LEFT] = (Vertex){ x_left, y_top, u_left, v_top };
    vertices[BOTTOM_RIGHT] = (Vertex){ x_right, y_bottom, u_right, v_bottom };
    vertices[TOP_RIGHT] = (Vertex){ x_right, y_top, u_right, v_top };
}

static GLuint create_frame_texture(void)
{
    const GLuint id = Texture_create(GL_LINEAR, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    return id;
}

// GigaScreen, the jailbars and the bus noise are drawn on the GPU into a copy of the frame that the display shader then reads
static void init_jailbars(void)
{
    bus_noise_texture = Texture_create(GL_NEAREST, GL_NEAREST);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, ULA_BUS_NOISE_WIDTH, ULA_FRAME_HEIGHT, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);

    glGenFramebuffers(FRAME_COUNT, prepared_framebuffers);
    for (int i = 0; i < FRAME_COUNT; i++)
    {
        prepared_textures[i] = create_frame_texture();
        glBindFramebuffer(GL_FRAMEBUFFER, prepared_framebuffers[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, prepared_textures[i], 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    jailbars_shader_id = Shader_compile(IDR_SHADER_JAILBARS_VERT, IDR_SHADER_JAILBARS_FRAG);
    glUseProgram(jailbars_shader_id);
    glUniform1i(glGetUniformLocation(jailbars_shader_id, "u_frame"), 0);
    glUniform1i(glGetUniformLocation(jailbars_shader_id, "u_bus_noise"), BUS_NOISE_TEXTURE_UNIT);
    glUniform1i(glGetUniformLocation(jailbars_shader_id, "u_previous_frame"), PREVIOUS_FRAME_TEXTURE_UNIT);
    u_mix_weight = glGetUniformLocation(jailbars_shader_id, "u_previous_weight");
    u_jailbars_level = glGetUniformLocation(jailbars_shader_id, "u_jailbars_level");
    u_bus_noise_level = glGetUniformLocation(jailbars_shader_id, "u_bus_noise_level");
    u_power_ripple_level = glGetUniformLocation(jailbars_shader_id, "u_power_ripple_level");
    u_noise_time = glGetUniformLocation(jailbars_shader_id, "u_time");
    u_line_pixels = glGetUniformLocation(jailbars_shader_id, "u_line_pixels");
}

static SignalShader load_signal_shader(int resource_id)
{
    const GLuint id = Shader_compile(IDR_SHADER_JAILBARS_VERT, resource_id);
    glUseProgram(id);
    glUniform2f(glGetUniformLocation(id, "u_frame_size"), TEXTURE_WIDTH, TEXTURE_HEIGHT);
    glUniform1f(glGetUniformLocation(id, "u_texels_per_pixel"), (float)SIGNAL_TEXELS_PER_PIXEL);
    glUniform1i(glGetUniformLocation(id, "u_previous_frame"), PREVIOUS_FRAME_TEXTURE_UNIT);

    return (SignalShader){
        .id = id,
        .pixels_per_cycle = glGetUniformLocation(id, "u_pixels_per_cycle"),
        .line_phase = glGetUniformLocation(id, "u_line_phase"),
        .frame_phases = glGetUniformLocation(id, "u_frame_phases"),
        .first_v_signs = glGetUniformLocation(id, "u_first_v_signs"),
        .previous_weight = glGetUniformLocation(id, "u_previous_weight")
    };
}

// The composite and RF filters decode the picture once per line of the Spectrum, not once per row of the window, which is too much for the
// graphics of some computers in full screen
static void init_signals(void)
{
    signal_texture = Texture_create(GL_LINEAR, GL_LINEAR);
    // Floating point: with the RF filter it has values under 0 and over 1
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, ULA_FRAME_WIDTH * SIGNAL_TEXELS_PER_PIXEL, ULA_FRAME_HEIGHT, 0, GL_RGBA, GL_FLOAT, NULL);

    glGenFramebuffers(1, &signal_framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, signal_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, signal_texture, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    composite_signal = load_signal_shader(IDR_SHADER_CRT_TV_COMPOSITE_SIGNAL_FRAG);
    rf_signal = load_signal_shader(IDR_SHADER_CRT_TV_RF_SIGNAL_FRAG);
}

static void bind_texture(int unit, GLuint id)
{
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, id);
    glActiveTexture(GL_TEXTURE0);
}

static void upload_frame(int frame, const uint32_t* pixels)
{
    glBindTexture(GL_TEXTURE_2D, frame_textures[frame]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT, GL_BGRA, GL_UNSIGNED_BYTE, pixels);
}

static void upload_bus_noise(void)
{
    glBindTexture(GL_TEXTURE_2D, bus_noise_texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ULA_BUS_NOISE_WIDTH, ULA_FRAME_HEIGHT, GL_RED, GL_UNSIGNED_BYTE, ULA_bus_noise);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

// Uploads the last frame, mixes it with the one before (GigaScreen), adds the jailbars and the other noises, and binds the result for the
// next shader. The ones that decode a PAL signal also need the previous frame, and the composite one mixes them itself, so its last one isn't
// mixed. Returns the weight that the shader has to use.
static float prepare_frames(void)
{
    const float previous_weight = Display_get_previous_frame_weight();
    const bool composite = shader_resource_id == DISPLAY_SHADER_ID_CRT_TV_COMPOSITE;
    const bool two_frames = (composite || shader_resource_id == DISPLAY_SHADER_ID_CRT_TV_RF) && previous_weight > 0.0f;
    const float mix_weight = composite ? 0.0f : previous_weight;
    const bool jailbars = Settings_current.display.jailbars > 0 && Model_current->has_jailbars;
    const bool bus_noise = ULA_bus_noise != NULL;
    const bool power_ripple = Settings_current.display.power_ripple > 0;
    const bool noise = jailbars || bus_noise || power_ripple;

    upload_frame(CURRENT_FRAME, Display_frame);
    if (previous_weight > 0.0f)
    {
        upload_frame(PREVIOUS_FRAME, Display_previous_frame);
    }

    const GLuint* textures = frame_textures;
    if (noise || mix_weight > 0.0f)
    {
        if (bus_noise)
        {
            upload_bus_noise();
        }
        bind_texture(BUS_NOISE_TEXTURE_UNIT, bus_noise_texture);
        bind_texture(PREVIOUS_FRAME_TEXTURE_UNIT, frame_textures[PREVIOUS_FRAME]);

        glViewport(0, 0, ULA_FRAME_WIDTH, ULA_FRAME_HEIGHT);
        glUseProgram(jailbars_shader_id);
        glUniform1f(u_jailbars_level, jailbars ? (float)Settings_current.display.jailbars / SETTINGS_DISPLAY_NOISE_LEVELS : 0.0f);
        glUniform1f(u_bus_noise_level, bus_noise ? (float)Settings_current.display.bus_noise / SETTINGS_DISPLAY_NOISE_LEVELS : 0.0f);
        glUniform1f(u_power_ripple_level, power_ripple ? (float)Settings_current.display.power_ripple / SETTINGS_DISPLAY_NOISE_LEVELS : 0.0f);
        glUniform1f(u_noise_time, (float)ULA_current_frame / FRAMES_PER_SECOND);
        glUniform1f(u_line_pixels, (float)(Model_current->tacts_per_line * 2));
        glBindVertexArray(VAO);

        for (int i = 0; i < (two_frames ? FRAME_COUNT : 1); i++)
        {
            glUniform1f(u_mix_weight, i == CURRENT_FRAME ? mix_weight : 0.0f);
            glBindTexture(GL_TEXTURE_2D, frame_textures[i]);
            glBindFramebuffer(GL_FRAMEBUFFER, prepared_framebuffers[i]);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, FULL_TARGET_VERTEX_COUNT);
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, (int)Display_viewport_width, (int)Display_viewport_height);
        textures = prepared_textures;
    }

    bind_texture(PREVIOUS_FRAME_TEXTURE_UNIT, textures[PREVIOUS_FRAME]);
    glBindTexture(GL_TEXTURE_2D, textures[CURRENT_FRAME]);
    return two_frames ? previous_weight : 0.0f;
}

// From the frames bound by prepare_frames. Leaves its picture bound, for the display shader
static void draw_signal(const SignalShader* shader, float previous_weight)
{
    glBindFramebuffer(GL_FRAMEBUFFER, signal_framebuffer);
    glViewport(0, 0, ULA_FRAME_WIDTH * SIGNAL_TEXELS_PER_PIXEL, ULA_FRAME_HEIGHT);
    glUseProgram(shader->id);
    set_signal_uniforms(shader, previous_weight);
    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, FULL_TARGET_VERTEX_COUNT);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, (int)Display_viewport_width, (int)Display_viewport_height);
    glBindTexture(GL_TEXTURE_2D, signal_texture);
}

// From the beam to the end of the frame
static void gray_out_undrawn(uint32_t* pixels)
{
    int beam_x;
    int beam_y;
    (void)ULA_get_beam_position(&beam_x, &beam_y);

    const int first = beam_y < 0 ? 0 : beam_y * ULA_FRAME_WIDTH + min(beam_x + PIXELS_PER_TACT, ULA_FRAME_WIDTH);
    for (int i = first; i < ULA_FRAME_SIZE; i++)
    {
        const uint32_t pixel = pixels[i];
        const uint32_t luma = (((pixel >> 16) & 0xff) * 77 + ((pixel >> 8) & 0xff) * 150 + (pixel & 0xff) * 29) >> 8;
        const uint32_t gray = UNDRAWN_BLACK + luma * 3 / 8;
        pixels[i] = (pixel & 0xff000000) | gray << 16 | gray << 8 | gray;
    }
}

// From the top left corner of the viewport, in its pixels
static void fill_rect(float left, float top, float right, float bottom)
{
    const int x = (int)roundf(left);
    const int y = (int)roundf(Display_viewport_height - bottom);
    glScissor(x, y, max(1, (int)roundf(right) - x), max(1, (int)roundf(Display_viewport_height - top) - y));
    glClear(GL_COLOR_BUFFER_BIT);
}

float Display_get_previous_frame_weight(void)
{
    switch (Settings_current.display.gigascreen)
    {
        case SETTINGS_GIGASCREEN_LOW:
            return GIGASCREEN_LOW_WEIGHT;
        case SETTINGS_GIGASCREEN_HIGH:
            return GIGASCREEN_HIGH_WEIGHT;
        default:
            return 0.0f;
    }
}

bool Display_init(void)
{
    glfwMakeContextCurrent(App_main_window);

    if (!gladLoadGL(glfwGetProcAddress))
    {
        return App_show_error("GLAD loader failed");
    }

    glfwMakeContextCurrent(NULL);

    return true;
}

void Display_lock(void)
{
#ifdef __APPLE__
    Window_macos_lock_context(App_main_window);
    Window_macos_lock_context(App_ui_window);
#endif
}

void Display_unlock(void)
{
#ifdef __APPLE__
    Window_macos_unlock_context(App_ui_window);
    Window_macos_unlock_context(App_main_window);
#endif
}

void Display_in_thread_init(void)
{
    glfwMakeContextCurrent(App_main_window);
    glfwSwapInterval(0);
    current_swap_interval = 0;

    Measure_note("OpenGL: %s, %s", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VERSION));

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);
    glGenBuffers(1, &EBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glVertexAttribPointer(ATTRIB_POSITION, 2, GL_FLOAT, GL_FALSE, (int)sizeof(vertices[0]), (const void*)offsetof(Vertex, x));
    glEnableVertexAttribArray(ATTRIB_POSITION);

    glVertexAttribPointer(ATTRIB_UV, 2, GL_FLOAT, GL_FALSE, (int)sizeof(vertices[0]), (const void*)offsetof(Vertex, u));
    glEnableVertexAttribArray(ATTRIB_UV);

    for (int i = 0; i < FRAME_COUNT; i++)
    {
        frame_textures[i] = create_frame_texture();
    }

    init_jailbars();
    init_signals();

    glClear(GL_COLOR_BUFFER_BIT);
    glfwSwapBuffers(App_main_window);

    Platform_atomic_store(&viewport_changed, true);

    Display_set_shader(Settings_current.display.shader_id);
}

void Display_in_thread_render(bool frame_in_progress)
{
    Display_frame = ULA_frame;
    Display_previous_frame = ULA_previous_frame;
    if (frame_in_progress)
    {
        ULA_get_frame_in_progress(frames_in_progress[CURRENT_FRAME], frames_in_progress[PREVIOUS_FRAME]);
        gray_out_undrawn(frames_in_progress[CURRENT_FRAME]);
        gray_out_undrawn(frames_in_progress[PREVIOUS_FRAME]);
        Display_frame = frames_in_progress[CURRENT_FRAME];
        Display_previous_frame = frames_in_progress[PREVIOUS_FRAME];
    }

    if (shader_changed)
    {
        update_shader();
        shader_changed = false;
    }

    bool update_screen_parameters = false;

    // Cleared before reading the values, so a change that arrives meanwhile is applied in the next frame
    if (Platform_atomic_exchange(&viewport_changed, false) || Settings_current.windows.ui_detached)
    {
        glViewport(0, 0, (int)Display_viewport_width, (int)Display_viewport_height);
        update_screen_parameters = true;
    }

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    const float previous_weight = prepare_frames();
    if (shader_resource_id == DISPLAY_SHADER_ID_CRT_TV_COMPOSITE)
    {
        draw_signal(&composite_signal, previous_weight);
    }
    else if (shader_resource_id == DISPLAY_SHADER_ID_CRT_TV_RF)
    {
        draw_signal(&rf_signal, previous_weight);
    }

    glUseProgram(shader_id); // The uniforms are set in the current program

    if (update_screen_parameters)
    {
        update_screen_quad();
        glUniform2f(u_viewport_size, Display_viewport_width, Display_viewport_height);
    }

    glUniform1i(u_scanlines, Settings_current.display.scanlines);

    // Ignored by the shaders that don't have it
    glUniform1f(u_time, (float)ULA_current_frame / FRAMES_PER_SECOND);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
    glDrawElements(GL_TRIANGLES, INDEX_COUNT, GL_UNSIGNED_INT, NULL);
}

void Display_render_beam(void)
{
    const int border_x = ULA_FRAME_BORDER - Settings_current.display.horizontal_border_size;
    const int border_y = ULA_FRAME_BORDER - Settings_current.display.vertical_border_size;
    int beam_x;
    int beam_y;
    if (Platform_get_ticks() / (PLATFORM_TICKS_PER_MILLISECOND * BEAM_FLASH_MILLISECONDS) % 2 != 0 || !ULA_get_beam_position(&beam_x, &beam_y) || beam_x < border_x || beam_x >= ULA_FRAME_WIDTH - border_x
        || beam_y < border_y || beam_y >= ULA_FRAME_HEIGHT - border_y)
    {
        return;
    }

    const float scale = Display_get_pixel_size();
    const float left = screen_x + (float)(beam_x - border_x) * scale;
    const float right = left + PIXELS_PER_TACT * scale;
    const float top = Display_viewport_height - screen_y - screen_height + (float)(beam_y - border_y) * scale;
    const float bottom = top + scale;

    glEnable(GL_SCISSOR_TEST);
    glClearColor(BEAM_COLOR, 1.0f);
    fill_rect(left - scale, top - scale, right + scale, top);
    fill_rect(left - scale, bottom, right + scale, bottom + scale);
    fill_rect(left - scale, top, left, bottom);
    fill_rect(right, top, right + scale, bottom);
    glDisable(GL_SCISSOR_TEST);
}

float Display_get_pixel_size(void)
{
    return screen_width / (float)(ULA_FRAME_WIDTH - (ULA_FRAME_BORDER - Settings_current.display.horizontal_border_size) * 2);
}

uint8_t* Display_read_screen(int* width, int* height)
{
    // The pixels with their centre inside the quad
    const int left = (int)ceilf(screen_x - 0.5f);
    const int bottom = (int)ceilf(screen_y - 0.5f);
    *width = (int)ceilf(screen_x + screen_width - 0.5f) - left;
    *height = (int)ceilf(screen_y + screen_height - 0.5f) - bottom;
    if (*width <= 0 || *height <= 0)
    {
        return NULL;
    }

    uint8_t* pixels = malloc((size_t)*width * (size_t)*height * 3);
    if (pixels != NULL)
    {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(left, bottom, *width, *height, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    }
    return pixels;
}

// Until Display_show_ui_window, everything is drawn in the texture of the detached UI, with the size of UI_set_viewport
void Display_start_ui_window(const float* background_color)
{
    const int width = UI_framebuffer_width;
    const int height = UI_framebuffer_height;

    if (ui_texture == 0)
    {
        ui_texture = Texture_create(GL_NEAREST, GL_NEAREST);
        glGenFramebuffers(1, &ui_framebuffer);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, ui_framebuffer);

    if (width != ui_texture_width || height != ui_texture_height)
    {
        glBindTexture(GL_TEXTURE_2D, ui_texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ui_texture, 0);
        ui_texture_width = width;
        ui_texture_height = height;
    }

    glViewport(0, 0, width, height);
    glClearColor(background_color[0], background_color[1], background_color[2], background_color[3]);
    glClear(GL_COLOR_BUFFER_BIT);
}

void Display_show_ui_window(void)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // The other context waits until the texture is finished
    GLsync finished = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();

    glfwMakeContextCurrent(App_ui_window);
    glWaitSync(finished, 0, GL_TIMEOUT_IGNORED);
    glDeleteSync(finished);

    if (ui_window_framebuffer == 0)
    {
        glfwSwapInterval(0); // Only the main window can wait for its monitor
        glGenFramebuffers(1, &ui_window_framebuffer);
    }

    // Attached in every frame, or this context could see an old version of the texture
    glBindFramebuffer(GL_READ_FRAMEBUFFER, ui_window_framebuffer);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ui_texture, 0);
    glBlitFramebuffer(0, 0, ui_texture_width, ui_texture_height, 0, 0, ui_texture_width, ui_texture_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glfwSwapBuffers(App_ui_window);

    glfwMakeContextCurrent(App_main_window);
}

void Display_in_thread_clean_up(void)
{
    // The framebuffer of the other context ends with its window
    glDeleteTextures(1, &ui_texture);
    glDeleteFramebuffers(1, &ui_framebuffer);
    glDeleteTextures(FRAME_COUNT, frame_textures);
    glDeleteTextures(FRAME_COUNT, prepared_textures);
    glDeleteTextures(1, &bus_noise_texture);
    glDeleteFramebuffers(FRAME_COUNT, prepared_framebuffers);
    glDeleteProgram(jailbars_shader_id);
    glDeleteTextures(1, &signal_texture);
    glDeleteFramebuffers(1, &signal_framebuffer);
    glDeleteProgram(composite_signal.id);
    glDeleteProgram(rf_signal.id);
    glDeleteBuffers(1, &EBO);
    glDeleteBuffers(1, &VBO);
    glDeleteVertexArrays(1, &VAO);
    glDeleteProgram(shader_id);
    glfwMakeContextCurrent(NULL);
}

// Returns true if it waited until the monitor showed the frame
bool Display_show_main_window(bool wait)
{
    const int interval = wait ? (int)Platform_atomic_load(&swap_interval) : 0;
    if (interval != current_swap_interval)
    {
        glfwSwapInterval(interval);
        current_swap_interval = interval;
    }

    glfwSwapBuffers(App_main_window);

    if (interval == 0)
    {
        return false;
    }

    // Without it the driver keeps several frames waiting, which delays the picture
    glFinish();
    return true;
}

// The refreshes of the monitor that each frame lasts, or 0 to show the frames at once
void Display_set_swap_interval(int interval)
{
    Platform_atomic_store(&swap_interval, interval);
}

void Display_set_viewport(float width, float height)
{
    Display_viewport_width = width;
    Display_viewport_height = height;
    Platform_atomic_store(&viewport_changed, true);
}

void Display_set_shader(int resource_id)
{
    shader_resource_id = resource_id;
    shader_changed = true;
}

void Display_set_full_screen(bool full_screen)
{
    Settings_current.display.full_screen = full_screen;
    App_update_full_screen();
}
