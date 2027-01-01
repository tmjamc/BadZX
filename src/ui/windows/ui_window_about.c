#include "ui_window_about.h"

#include <stdio.h>
#include "glad/gl.h"
#include "app_version.h"
#include "jobs.h"
#include "platform.h"
#include "ui_main.h"
#include "ui_theme.h"
#include "ui_text.h"
#include "ui_button.h"
#include "ui_window_notification.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MESSAGE_SIZE         1024
#define BUTTON_WIDTH         140.0f
#define BUTTON_CLOSE_WIDTH   80.0f
#define BUTTON_COUNT         3

#define WEB_PAGE       "https://github.com/tmjamc/BadZX"
#define PROBLEMS_PAGE  WEB_PAGE "/issues"

#define MESSAGE_PAGE_ERROR UI_TEXT_ICON_WARNING " Page not opened." UI_TEXT_DETAIL "It's at github.com/tmjamc/BadZX."

#if defined(_WIN32)
#define SYSTEM_NAME "Windows, x64"
#elif defined(__APPLE__)
#define SYSTEM_NAME "macOS, Apple chip"
#else
#define SYSTEM_NAME "Linux, x64"
#endif

typedef struct
{
    const char* address;
    bool opened;
} Page;

static Page web_page = { WEB_PAGE, false };
static Page problems_page = { PROBLEMS_PAGE, false };
static char message[MESSAGE_SIZE];

static void page_work(void* data)
{
    Page* page = data;
    page->opened = Platform_open_in_browser(page->address);
}

static void page_done(void* data, bool completed)
{
    if (completed && !((const Page*)data)->opened)
    {
        UI_window_notification_notify(UI_NOTIFICATION_TYPE_MESSAGE, MESSAGE_PAGE_ERROR);
    }
}

// In a job, because the system can take a while to start the browser
static void web_page_click(void)
{
    Jobs_run(page_work, page_done, &web_page);
}

static void problems_click(void)
{
    Jobs_run(page_work, page_done, &problems_page);
}

static void close_click(void)
{
    UI_window_close(&UI_window_about, true);
}

static void render(UI_Window* window)
{
    if (!UI_window_render(window))
    {
        return;
    }

    const float padding = UI_theme_current->WINDOW_CLIENT_PADDING;
    UI_text_render(message, window->x + padding, window->y + UI_theme_current->WINDOW_TITLE_BAR_HEIGHT + padding, UI_theme_current->CONTROLS_TEXT_COLOR);

    UI_button_row_render_right(window, (UI_Button[])
    {
        { .text = "Web page", .width = BUTTON_WIDTH, .click = web_page_click },
        { .text = "Report a problem", .width = BUTTON_WIDTH, .click = problems_click },
        { .text = "Close", .width = BUTTON_CLOSE_WIDTH, .click = close_click }
    }, BUTTON_COUNT);
}

UI_Window UI_window_about =
{
    "About BadZX", 0.0f, 0.0f, 0.0f, 0.0f,
    UI_WINDOW_MODAL | UI_WINDOW_PINNED | UI_WINDOW_FIXED_SIZE,
    render,
    .on_accept = close_click
};

static const char* get_graphics_text(GLenum name)
{
    const char* text = (const char*)glGetString(name);
    return text != NULL ? text : "unknown";
}

void UI_window_about_open(void)
{
    snprintf(message, sizeof(message),
        "BadZX v" APP_VERSION "\n"
        UI_TEXT_DIM "Emulates the bad to make it good." UI_TEXT_DIM "\n"
        "\n"
        "A ZX Spectrum emulator, free and open source.\n"
        "\xc2\xa9 2027 tmjamc, MIT License.\n"
        "The licenses of its libraries and fonts are in THIRD_PARTY_LICENSES.txt.\n"
        "\n"
        UI_TEXT_DIM "System: " UI_TEXT_DIM SYSTEM_NAME "\n"
        UI_TEXT_DIM "Graphics: " UI_TEXT_DIM "%s\n"
        UI_TEXT_DIM "OpenGL: " UI_TEXT_DIM "%s",
        get_graphics_text(GL_RENDERER), get_graphics_text(GL_VERSION));

    UI_window_fit_message(&UI_window_about, message, BUTTON_WIDTH * BUTTON_COUNT + UI_theme_current->CONTROLS_MARGIN * (BUTTON_COUNT - 1));
    UI_window_about.flags |= UI_WINDOW_INITIAL_CENTER_X | UI_WINDOW_INITIAL_CENTER_Y;
    UI_window_open(&UI_window_about);
}
