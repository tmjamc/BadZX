#include "ui_window_printer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "glad/gl.h"
#include "compiler.h"
#include "settings.h"
#include "models.h"
#include "textures.h"
#include "screenshot.h"
#include "zx_printer.h"
#include "ui_main.h"
#include "ui_text.h"
#include "ui_rect.h"
#include "ui_theme.h"
#include "ui_button.h"
#include "ui_check.h"
#include "ui_scrollbar.h"
#include "ui_window_confirm.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAPER_MARGIN     8.0f
#define PAPER_WIDTH      ((float)ZX_PRINTER_WIDTH + PAPER_MARGIN * 2.0f)
#define SCROLLBAR_GAP    2.0f
#define BUTTON_WIDTH     64.0f
#define WHEEL_ROW        5 // 24 rows of dots in each step of the wheel
#define PAPER_BRIGHTNESS 205 // Aluminium
#define BURNT_BRIGHTNESS 35
#define PAPER_COLOR      (float[]){ PAPER_BRIGHTNESS / 255.0f, PAPER_BRIGHTNESS / 255.0f, PAPER_BRIGHTNESS / 255.0f, 1.0f }
#define PICTURE_COLOR    (float[]){ 1.0f, 1.0f, 1.0f, 1.0f }
#define PICTURE_PAPER    255
#define PICTURE_INK      0
#define MM_PER_ROW       (92.0f / ZX_PRINTER_WIDTH) // The dots are square

static UI_Scrollbar scrollbar = { .orientation = 1 };
static int top_row = 0;
static bool follows_end = true;
static uint32_t saved_version = 0; // Of the last paper whose file was written

// The rows that are seen
static GLuint texture = 0;
static uint32_t texture_version = 0;
static int texture_top = -1;
static int texture_rows = 0;

// One byte for each dot
static void draw_row(int row, uint8_t* pixels, uint8_t paper, uint8_t ink)
{
    const uint8_t* dots = ZX_printer_get_row(row);
    for (int x = 0; x < ZX_PRINTER_WIDTH; x++)
    {
        pixels[x] = (dots[x / 8] & (0x80 >> (x % 8))) ? ink : paper;
    }
}

static void connected_click(void)
{
    Settings_current.devices.zx_printer = !Settings_current.devices.zx_printer;
    ZX_printer_reset();
}

static void save_click(void)
{
    const int rows = ZX_printer_get_row_count();
    uint8_t* pixels = rows > 0 ? malloc((size_t)rows * ZX_PRINTER_WIDTH) : NULL;
    if (pixels == NULL)
    {
        return;
    }

    for (int i = 0; i < rows; i++)
    {
        draw_row(rows - 1 - i, pixels + (size_t)i * ZX_PRINTER_WIDTH, PICTURE_PAPER, PICTURE_INK);
    }

    Screenshot_save_picture(pixels, ZX_PRINTER_WIDTH, rows, 1, "ZX Printer", "Paper", ZX_printer_version, &saved_version);
}

static void cut_paper(void)
{
    ZX_printer_cut_paper();
    top_row = 0;
    follows_end = true;
}

static void cut_click(void)
{
    if (ZX_printer_version == saved_version)
    {
        cut_paper();
        return;
    }

    UI_window_confirm_show("Throw the paper away", "The paper hasn't been saved. Do you want to throw it away?", "Throw away", "Cancel", cut_paper);
}

static void set_top_row(int row, int last_top)
{
    top_row = max(0, min(row, last_top));
    follows_end = top_row == last_top;
}

static int get_visible_rows(void)
{
    return (int)scrollbar.parent_size;
}

static void wheel(int16_t delta_x, int16_t delta_y)
{
    (void)delta_x;
    set_top_row(top_row - delta_y / WHEEL_ROW, max(ZX_printer_get_row_count() - get_visible_rows(), 0));
}

static void update_texture(int rows)
{
    if (texture != 0 && texture_version == ZX_printer_version && texture_top == top_row && texture_rows == rows)
    {
        return;
    }

    uint8_t* line = malloc(ZX_PRINTER_WIDTH);
    uint32_t* pixels = malloc((size_t)rows * ZX_PRINTER_WIDTH * sizeof(uint32_t));
    if (line != NULL && pixels != NULL)
    {
        for (int y = 0; y < rows; y++)
        {
            draw_row(top_row + y, line, PAPER_BRIGHTNESS, BURNT_BRIGHTNESS);
            for (int x = 0; x < ZX_PRINTER_WIDTH; x++)
            {
                pixels[y * ZX_PRINTER_WIDTH + x] = 0xff000000 | line[x] * 0x010101u;
            }
        }

        Texture_load_picture(&texture, ZX_PRINTER_WIDTH, rows, GL_BGRA, pixels);
        texture_version = ZX_printer_version;
        texture_top = top_row;
        texture_rows = rows;
    }
    free(pixels);
    free(line);
}

static void render_scrollbar(const UI_Window* window, float x, float y, int row_count, int last_top)
{
    scrollbar.x = x;
    scrollbar.y = y;
    scrollbar.client_size = (float)row_count;
    (void)UI_scrollbar_update(&scrollbar);

    if (UI_dragging_scrollbar == &scrollbar)
    {
        set_top_row((int)roundf(scrollbar.thumb_position / max(scrollbar.track_size - scrollbar.thumb_size, 1.0f) * (float)last_top), last_top);
    }
    else if (last_top > 0)
    {
        scrollbar.thumb_position = (float)top_row / (float)last_top * (scrollbar.track_size - scrollbar.thumb_size);
    }

    if (last_top > 0)
    {
        UI_scrollbar_render(window, &scrollbar);
    }
}

static void render_paper(const UI_Window* window, float x, float y, float height)
{
    scrollbar.parent_size = height;

    const int row_count = ZX_printer_get_row_count();
    const int last_top = max(row_count - get_visible_rows(), 0);
    set_top_row(follows_end ? last_top : top_row, last_top);

    UI_rect_fill(x, y, PAPER_WIDTH, height, 0.0f, UI_theme_current->CONTROLS_BACKGROUND_COLOR);
    render_scrollbar(window, x + PAPER_WIDTH + SCROLLBAR_GAP, y, row_count, last_top);

    const int rows = min(row_count - top_row, get_visible_rows());
    if (rows > 0)
    {
        update_texture(rows);
        UI_rect_fill(x, y, PAPER_WIDTH, (float)rows, 0.0f, PAPER_COLOR);
        UI_text_render_texture(texture, x + PAPER_MARGIN, y, ZX_PRINTER_WIDTH, (float)rows, PICTURE_COLOR);
    }

    if (UI_dragging_scrollbar == NULL && UI_is_mouse_over(window, x, y, PAPER_WIDTH, height))
    {
        UI_set_hover_wheel(NULL, wheel);
    }
}

static void render_state(float x, float y)
{
    char text[64];
    const int rows = ZX_printer_get_row_count();

    if (Settings_current.devices.zx_printer && Settings_current.sound.dac == SETTINGS_DAC_COVOX && Model_current->id != MODEL_SCORPION_256K_ID)
    {
        snprintf(text, sizeof(text), "The Covox is silent: same port.");
    }
    else if (rows >= ZX_PRINTER_ROWS_MAX)
    {
        snprintf(text, sizeof(text), "The roll has run out. Cut the paper.");
    }
    else if (rows == 0)
    {
        snprintf(text, sizeof(text), "No paper printed.");
    }
    else
    {
        snprintf(text, sizeof(text), "%.1f cm of paper", (float)rows * MM_PER_ROW / 10.0f);
    }

    UI_text_render(text, x, y, UI_theme_current->CONTROLS_DIM_TEXT_COLOR);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float left_x = window->x + UI_theme_current->WINDOW_CLIENT_PADDING;
    const float right_x = window->x + window->width - UI_theme_current->WINDOW_CLIENT_PADDING;
    const float bottom_y = window->y + window->height - UI_theme_current->WINDOW_CLIENT_PADDING;
    const float margin = UI_theme_current->CONTROLS_MARGIN;
    const uint16_t flags = (uint16_t)(UI_BUTTON_TEXT_CENTER | (ZX_printer_get_row_count() > 0 ? 0 : UI_BUTTON_DISABLED));
    float x = left_x;
    float y = window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + UI_theme_current->WINDOW_CLIENT_PADDING;

    UI_check_render(window, &(UI_Check){ "Connected", 0.0f, UI_theme_current->BUTTON_HEIGHT, 0, Settings_current.devices.zx_printer, connected_click }, &x, &y);

    x = right_x - BUTTON_WIDTH * 2.0f - margin;
    if (UI_button_render(window, &(UI_Button){ "Save", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, flags, save_click }, &x, &y))
    {
        UI_set_tooltip("Save the paper as a picture, in the folder of the screenshots");
    }

    x = right_x - BUTTON_WIDTH;
    if (UI_button_render(window, &(UI_Button){ "Cut", BUTTON_WIDTH, UI_theme_current->BUTTON_HEIGHT, flags, cut_click }, &x, &y))
    {
        UI_set_tooltip("Throw the paper away and start with a new roll");
    }

    y += UI_theme_current->BUTTON_HEIGHT + margin;
    const float state_y = bottom_y - UI_text_line_height();
    render_paper(window, left_x, y, floorf(state_y - margin - y));
    render_state(left_x, state_y);
}

static void on_close(void)
{
    UI_window_save_layout(&UI_window_printer, &Settings_current.windows.printer);
}

UI_Window UI_window_printer =
{
    "ZX Printer", 0.0f, 0.0f, 0.0f, 0.0f,
    0,
    render, on_close,
    0.0f, 220.0f, 0.0f, 4000.0f
};

void UI_window_printer_open(void)
{
    // Always as wide as the paper
    const float width = PAPER_WIDTH + SCROLLBAR_GAP + UI_theme_current->SCROLLBAR_WIDTH + UI_theme_current->WINDOW_CLIENT_PADDING * 2.0f;
    UI_window_printer.min_width = width;
    UI_window_printer.max_width = width;

    if (!UI_window_restore_layout(&UI_window_printer, &Settings_current.windows.printer))
    {
        UI_window_printer.width = width;
        UI_window_printer.height = 360.0f;
        UI_window_printer.x = UI_viewport_width - width - 10.0f;
        UI_window_printer.y = 10.0f;
    }

    UI_window_open(&UI_window_printer);
}

void UI_window_printer_clean_up(void)
{
    glDeleteTextures(1, &texture);
    texture = 0;
}
