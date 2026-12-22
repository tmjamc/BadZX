#include "ui_edit.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "ui_main.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_line.h"
#include "ui_theme.h"
#include "glad/gl.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define UI_CARET_BLINK_TICKS      UI_ticks_per_second.QuadPart
#define UI_CARET_BLINK_TICKS_HALF (UI_CARET_BLINK_TICKS / 2)
#define UI_CARET_DELAY_TICKS      (UI_CARET_BLINK_TICKS / 2)

#define EDIT_MARGIN_X             6.0f
#define EDIT_MARGIN_Y             2.0f

enum
{
    EDIT_KIND_NONE = 0,
    EDIT_KIND_TYPE,
    EDIT_KIND_BACKSPACE,
    EDIT_KIND_DELETE,
    EDIT_KIND_OTHER
};

enum
{
    CLASS_SPACE,
    CLASS_WORD,
    CLASS_OTHER
};

typedef enum
{
    DRAG_CHARACTERS,
    DRAG_WORDS,
    DRAG_ALL
} DragMode;

static LARGE_INTEGER idle_tick = { .QuadPart = 0 };
static LARGE_INTEGER current_tick = { .QuadPart = 0 };

static bool dragging = false;
static UI_Edit* drag_edit = NULL;
static DragMode drag_mode = DRAG_CHARACTERS;
static int drag_anchor_start = 0;
static int drag_anchor_end = 0;

static UI_Edit* last_click_edit = NULL;
static LARGE_INTEGER last_click_tick = { .QuadPart = 0 };
static int last_click_x = 0;
static int last_click_y = 0;
static int click_count = 0;

static bool skip_control_char = false;

static int text_length(const UI_Edit* edit)
{
    return (int)strlen(edit->text);
}

static bool is_editable(const UI_Edit* edit)
{
    return (edit->flags & (UI_EDIT_DISABLED | UI_EDIT_READ_ONLY)) == 0;
}

static void reset_caret_blink(void)
{
    idle_tick.QuadPart = current_tick.QuadPart + UI_CARET_DELAY_TICKS;
}

static void clamp_carets(UI_Edit* edit)
{
    const int len = text_length(edit);

    if (edit->caret_position > len)
    {
        edit->caret_position = len;
    }

    if (edit->caret_start < 0)
    {
        edit->caret_start = 0;
    }

    if (edit->caret_start > len)
    {
        edit->caret_start = len;
    }
}

static void selection_bounds(const UI_Edit* edit, int* start, int* end)
{
    if (edit->caret_start < edit->caret_position)
    {
        *start = edit->caret_start;
        *end = edit->caret_position;
    }
    else
    {
        *start = edit->caret_position;
        *end = edit->caret_start;
    }
}

static float width_of(const UI_Edit* edit, int count)
{
    return count <= 0 ? 0.0f : (float)UI_text_length_count(edit->text, (uint16_t)count, (uint16_t)-1);
}

static int caret_index_at(const UI_Edit* edit, float x)
{
    const int len = text_length(edit);

    if (x <= 0.0f || len == 0)
    {
        return 0;
    }

    if (x >= width_of(edit, len))
    {
        return len;
    }

    int count = (int)UI_text_length_count(edit->text, (uint16_t)-1, (uint16_t)x);
    if (count >= len)
    {
        return len;
    }

    const float left = width_of(edit, count);
    const float right = width_of(edit, count + 1);

    return (x - left >= (right - left) * 0.5f) ? count + 1 : count;
}

static int char_class(char c)
{
    const unsigned char u = (unsigned char)c;

    if (u == ' ' || u == '\t')
    {
        return CLASS_SPACE;
    }

    if ((u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || u == '_' || u >= 128)
    {
        return CLASS_WORD;
    }

    return CLASS_OTHER;
}

static int previous_word(const UI_Edit* edit, int pos)
{
    while (pos > 0 && char_class(edit->text[pos - 1]) == CLASS_SPACE)
    {
        pos--;
    }

    if (pos > 0)
    {
        const int cls = char_class(edit->text[pos - 1]);
        while (pos > 0 && char_class(edit->text[pos - 1]) == cls)
        {
            pos--;
        }
    }

    return pos;
}

static int next_word(const UI_Edit* edit, int pos)
{
    const int len = text_length(edit);

    if (pos < len)
    {
        const int cls = char_class(edit->text[pos]);
        if (cls != CLASS_SPACE)
        {
            while (pos < len && char_class(edit->text[pos]) == cls)
            {
                pos++;
            }
        }
    }

    while (pos < len && char_class(edit->text[pos]) == CLASS_SPACE)
    {
        pos++;
    }

    return pos;
}

static void word_range_at(const UI_Edit* edit, int pos, int* start, int* end)
{
    const int len = text_length(edit);

    if (len == 0)
    {
        *start = *end = 0;
        return;
    }

    if (pos >= len)
    {
        pos = len - 1;
    }

    const int cls = char_class(edit->text[pos]);
    int s = pos;
    int e = pos + 1;

    while (s > 0 && char_class(edit->text[s - 1]) == cls)
    {
        s--;
    }

    while (e < len && char_class(edit->text[e]) == cls)
    {
        e++;
    }

    if (cls != CLASS_SPACE)
    {
        while (e < len && char_class(edit->text[e]) == CLASS_SPACE)
        {
            e++;
        }
    }

    *start = s;
    *end = e;
}

static void begin_edit(UI_Edit* edit, uint8_t kind)
{
    const bool continues = kind != EDIT_KIND_OTHER && edit->last_edit == kind && edit->last_edit_caret == edit->caret_position && edit->caret_start == edit->caret_position;

    if (!continues)
    {
        strcpy(edit->undo_text, edit->text);
        edit->undo_caret_position = edit->caret_position;
        edit->undo_caret_start = edit->caret_start;
        edit->has_undo = true;
    }

    edit->last_edit = kind;
}

static void end_edit(UI_Edit* edit)
{
    edit->last_edit_caret = edit->caret_position;
    reset_caret_blink();
}

static void delete_range(UI_Edit* edit, int start, int end)
{
    const int len = text_length(edit);

    memmove(edit->text + start, edit->text + end, len - end + 1);
    edit->caret_position = start;
    edit->caret_start = start;
}

static int free_room(const UI_Edit* edit)
{
    int start, end;
    selection_bounds(edit, &start, &end);

    return UI_EDIT_MAX_LENGTH - (text_length(edit) - (end - start));
}

static int insert_text(UI_Edit* edit, const char* s, int count)
{
    const int room = free_room(edit);

    if (count > room)
    {
        count = room;
    }

    if (count <= 0)
    {
        return 0;
    }

    if (edit->caret_start != edit->caret_position)
    {
        int start, end;
        selection_bounds(edit, &start, &end);
        delete_range(edit, start, end);
    }

    const int len = text_length(edit);

    memmove(edit->text + edit->caret_position + count, edit->text + edit->caret_position, len - edit->caret_position + 1);
    memcpy(edit->text + edit->caret_position, s, count);

    edit->caret_position += count;
    edit->caret_start = edit->caret_position;

    return count;
}

static HWND clipboard_owner(void)
{
    HWND hwnd = GetActiveWindow();

    if (hwnd == NULL)
    {
        hwnd = GetForegroundWindow();
    }

    return hwnd;
}

static void clipboard_set_text(const char* s, int count)
{
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)count + 1);
    if (memory == NULL)
    {
        return;
    }

    char* dest = (char*)GlobalLock(memory);
    if (dest == NULL)
    {
        GlobalFree(memory);
        return;
    }

    memcpy(dest, s, count);
    dest[count] = 0;
    GlobalUnlock(memory);

    if (!OpenClipboard(clipboard_owner()))
    {
        GlobalFree(memory);
        return;
    }

    EmptyClipboard();

    if (SetClipboardData(CF_TEXT, memory) == NULL)
    {
        GlobalFree(memory);
    }

    CloseClipboard();
}

static int clipboard_get_text(char* buffer, int size)
{
    int count = 0;

    if (!IsClipboardFormatAvailable(CF_TEXT) || !OpenClipboard(clipboard_owner()))
    {
        return 0;
    }

    HANDLE memory = GetClipboardData(CF_TEXT);
    if (memory != NULL)
    {
        const char* source = (const char*)GlobalLock(memory);
        if (source != NULL)
        {
            for (; *source && *source != '\r' && *source != '\n' && count < size; source++)
            {
                if (UI_text_is_valid_char(*source))
                {
                    buffer[count++] = *source;
                }
            }

            GlobalUnlock(memory);
        }
    }

    CloseClipboard();

    return count;
}

bool UI_edit_has_selection(const UI_Edit* edit)
{
    return edit->caret_start != edit->caret_position && edit->caret_position >= 0;
}

void UI_edit_select_all(UI_Edit* edit)
{
    edit->caret_start = 0;
    edit->caret_position = text_length(edit);
    edit->last_edit = EDIT_KIND_NONE;
    reset_caret_blink();
}

void UI_edit_copy(UI_Edit* edit)
{
    clamp_carets(edit);

    if (UI_edit_has_selection(edit))
    {
        int start, end;
        selection_bounds(edit, &start, &end);
        clipboard_set_text(edit->text + start, end - start);
    }
}

void UI_edit_cut(UI_Edit* edit)
{
    clamp_carets(edit);

    if (!UI_edit_has_selection(edit))
    {
        return;
    }

    UI_edit_copy(edit);

    if (is_editable(edit))
    {
        int start, end;
        selection_bounds(edit, &start, &end);

        begin_edit(edit, EDIT_KIND_OTHER);
        delete_range(edit, start, end);
        end_edit(edit);
    }
}

void UI_edit_paste(UI_Edit* edit)
{
    if (!is_editable(edit))
    {
        return;
    }

    clamp_carets(edit);

    char buffer[UI_EDIT_MAX_LENGTH + 1];
    const int count = clipboard_get_text(buffer, UI_EDIT_MAX_LENGTH);

    if (count > 0 && free_room(edit) > 0)
    {
        begin_edit(edit, EDIT_KIND_OTHER);
        insert_text(edit, buffer, count);
        end_edit(edit);
    }
}

bool UI_edit_can_undo(const UI_Edit* edit)
{
    return edit->has_undo && is_editable(edit);
}

void UI_edit_undo(UI_Edit* edit)
{
    if (!UI_edit_can_undo(edit))
    {
        return;
    }

    char current[UI_EDIT_MAX_LENGTH + 1];
    strcpy(current, edit->text);
    const int current_position = edit->caret_position;
    const int current_start = edit->caret_start;

    strcpy(edit->text, edit->undo_text);
    edit->caret_position = edit->undo_caret_position;
    edit->caret_start = edit->undo_caret_start;

    strcpy(edit->undo_text, current);
    edit->undo_caret_position = current_position;
    edit->undo_caret_start = current_start;

    clamp_carets(edit);
    edit->last_edit = EDIT_KIND_NONE;
    reset_caret_blink();
}

static void mouse_pressed(UI_Edit* edit, int pos)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);

    const int mouse_x = (int)UI_mouse_x;
    const int mouse_y = (int)UI_mouse_y;

    const bool repeated = last_click_edit == edit &&
        (now.QuadPart - last_click_tick.QuadPart) * 1000 <= (long long)GetDoubleClickTime() * UI_ticks_per_second.QuadPart &&
        abs(mouse_x - last_click_x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
        abs(mouse_y - last_click_y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;

    click_count = repeated ? (click_count % 3) + 1 : 1;
    last_click_edit = edit;
    last_click_tick = now;
    last_click_x = mouse_x;
    last_click_y = mouse_y;

    edit->last_edit = EDIT_KIND_NONE;
    drag_mode = DRAG_CHARACTERS;

    if (click_count == 2)
    {
        word_range_at(edit, pos, &drag_anchor_start, &drag_anchor_end);
        edit->caret_start = drag_anchor_start;
        edit->caret_position = drag_anchor_end;
        drag_mode = DRAG_WORDS;
    }
    else if (click_count == 3)
    {
        UI_edit_select_all(edit);
        drag_mode = DRAG_ALL;
    }
    else
    {
        if ((GetKeyState(VK_SHIFT) & 0x8000) == 0)
        {
            edit->caret_start = pos;
        }

        edit->caret_position = pos;
    }
}

static void mouse_dragged(UI_Edit* edit, int pos)
{
    if (drag_mode == DRAG_CHARACTERS)
    {
        edit->caret_position = pos;
    }
    else if (drag_mode == DRAG_WORDS)
    {
        int start, end;
        word_range_at(edit, pos, &start, &end);

        if (start < drag_anchor_start)
        {
            edit->caret_start = drag_anchor_end;
            edit->caret_position = start;
        }
        else
        {
            edit->caret_start = drag_anchor_start;
            edit->caret_position = end > drag_anchor_end ? end : drag_anchor_end;
        }
    }
}

bool UI_edit_render(const UI_Window *parent_window, UI_Edit *edit, float *x, float *y)
{
    if (dragging && !UI_mouse_button_pressed[0])
    {
        dragging = false;
        drag_edit = NULL;
    }

    const bool hover = parent_window == UI_window_under_mouse && (~edit->flags & UI_EDIT_DISABLED) && UI_mouse_x >= *x && UI_mouse_x <= *x + edit->width && UI_mouse_y >= *y && UI_mouse_y <= *y + edit->height;

    UI_rect_render(*x, *y, edit->width, edit->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->WINDOW_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, (hover || UI_active_editor == edit) ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR : UI_theme_current->CONTROLS_BORDER_COLOR, false);

    glEnable(GL_SCISSOR_TEST);

    *x += EDIT_MARGIN_X;
    *y += EDIT_MARGIN_Y;

    glScissor((int)(*x), (int)(UI_viewport_height - *y - edit->height), (int)(edit->width - 12.0f), (int)(edit->height - 4.0f));

    if (UI_active_editor == edit)
    {
        if (edit->caret_position == -1)
        {
            edit->caret_position = text_length(edit);
            edit->caret_start = 0;
            edit->last_edit = EDIT_KIND_NONE;
        }

        clamp_carets(edit);

        if (dragging && drag_edit == edit)
        {
            edit->clicked_x = (float)UI_mouse_x;
        }

        if (edit->clicked_x != 0.0f)
        {
            const int pos = caret_index_at(edit, edit->clicked_x - *x - edit->offset_x);

            if (dragging && drag_edit == edit)
            {
                mouse_dragged(edit, pos);
            }
            else
            {
                mouse_pressed(edit, pos);
            }

            edit->clicked_x = 0.0f;
            reset_caret_blink();
        }

        const int len = text_length(edit);
        const float view_width = edit->width - 12.0f;
        const float text_width = width_of(edit, len);
        const float caret_x = width_of(edit, edit->caret_position) + 1.0f;
        const float caret_start_x = edit->caret_start == edit->caret_position ? caret_x : width_of(edit, edit->caret_start) + 1.0f;

        if (caret_x + edit->offset_x > view_width)
        {
            edit->offset_x = view_width - caret_x;
        }

        if (caret_x + edit->offset_x < 0.0f)
        {
            edit->offset_x = 1.0f - caret_x;
        }

        if (text_width + 1.0f + edit->offset_x < view_width)
        {
            edit->offset_x = view_width - text_width - 1.0f;
        }

        if (edit->offset_x > 0.0f)
        {
            edit->offset_x = 0.0f;
        }

        if (caret_start_x < caret_x)
        {
            UI_rect_render(*x + caret_start_x + edit->offset_x, *y - 2, caret_x - caret_start_x, edit->height - 6.0f, 0.0f, 0.0f, 0.0f, UI_theme_current->EDIT_SELECTION_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
        }
        else if (caret_start_x > caret_x)
        {
            UI_rect_render(*x + caret_x + edit->offset_x, *y - 2, caret_start_x - caret_x, edit->height - 6.0f, 0.0f, 0.0f, 0.0f, UI_theme_current->EDIT_SELECTION_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, UI_THEME_COLOR_TRANSPARENT, false);
        }

        UI_text_render(edit->text, *x + edit->offset_x, *y, UI_theme_current->CONTROLS_TEXT_COLOR);

        QueryPerformanceCounter(&current_tick);

        if (current_tick.QuadPart < idle_tick.QuadPart || ((current_tick.QuadPart - idle_tick.QuadPart) % UI_CARET_BLINK_TICKS) > UI_CARET_BLINK_TICKS_HALF)
        {
            UI_line_render(*x + caret_x + edit->offset_x, *y - 2, *x + caret_x + edit->offset_x, *y + edit->height - 8.0f, UI_theme_current->EDIT_CARET_COLOR);
        }
    }
    else
    {
        edit->offset_x = 0.0f;
        UI_text_render(edit->text, *x, *y, UI_theme_current->CONTROLS_TEXT_COLOR);
    }

    *x -= EDIT_MARGIN_X;
    *y -= EDIT_MARGIN_Y;

    glDisable(GL_SCISSOR_TEST);

    if (hover)
    {
        UI_set_hover(edit, UI_editor_click);

        if (!dragging && UI_mouse_button_pressed[0])
        {
            dragging = true;
            drag_edit = edit;
        }
    }

    return hover;
}

static void move_caret(UI_Edit* edit, int position, bool extend)
{
    edit->caret_position = position;

    if (!extend)
    {
        edit->caret_start = position;
    }

    edit->last_edit = EDIT_KIND_NONE;
}

static void erase(UI_Edit* edit, bool backwards, bool by_word)
{
    if (!is_editable(edit))
    {
        return;
    }

    int start, end;

    if (UI_edit_has_selection(edit))
    {
        selection_bounds(edit, &start, &end);
        begin_edit(edit, EDIT_KIND_OTHER);
    }
    else if (backwards)
    {
        if (edit->caret_position == 0)
        {
            return;
        }

        end = edit->caret_position;
        start = by_word ? previous_word(edit, end) : end - 1;
        begin_edit(edit, by_word ? EDIT_KIND_OTHER : EDIT_KIND_BACKSPACE);
    }
    else
    {
        if (edit->caret_position >= text_length(edit))
        {
            return;
        }

        start = edit->caret_position;
        end = by_word ? next_word(edit, start) : start + 1;
        begin_edit(edit, by_word ? EDIT_KIND_OTHER : EDIT_KIND_DELETE);
    }

    delete_range(edit, start, end);
    end_edit(edit);
}

void UI_edit_key_event(UI_Edit *edit, uint8_t key, bool pressed, bool shift, bool ctrl, bool alt)
{
    if (!pressed)
    {
        return;
    }

    reset_caret_blink();
    clamp_carets(edit);

    skip_control_char = false;

    if (ctrl && !alt)
    {
        switch (key)
        {
            case 'A': UI_edit_select_all(edit); skip_control_char = true; return;
            case 'C': UI_edit_copy(edit); skip_control_char = true; return;
            case 'X': UI_edit_cut(edit); skip_control_char = true; return;
            case 'V': UI_edit_paste(edit); skip_control_char = true; return;
            case 'Z': UI_edit_undo(edit); skip_control_char = true; return;
            case VK_INSERT: UI_edit_copy(edit); return;
        }
    }

    const int len = text_length(edit);

    switch (key)
    {
        case VK_LEFT:
            if (ctrl)
            {
                move_caret(edit, previous_word(edit, edit->caret_position), shift);
            }
            else if (!shift && UI_edit_has_selection(edit))
            {
                int start, end;
                selection_bounds(edit, &start, &end);
                move_caret(edit, start, false);
            }
            else
            {
                move_caret(edit, edit->caret_position > 0 ? edit->caret_position - 1 : 0, shift);
            }
            break;

        case VK_RIGHT:
            if (ctrl)
            {
                move_caret(edit, next_word(edit, edit->caret_position), shift);
            }
            else if (!shift && UI_edit_has_selection(edit))
            {
                int start, end;
                selection_bounds(edit, &start, &end);
                move_caret(edit, end, false);
            }
            else
            {
                move_caret(edit, edit->caret_position < len ? edit->caret_position + 1 : len, shift);
            }
            break;

        case VK_HOME:
            move_caret(edit, 0, shift);
            break;

        case VK_END:
            move_caret(edit, len, shift);
            break;

        case VK_DELETE:
            if (shift && !ctrl)
            {
                UI_edit_cut(edit);
            }
            else
            {
                erase(edit, false, ctrl);
            }
            break;

        case VK_BACK:
            if (alt && !ctrl && !shift)
            {
                UI_edit_undo(edit);
            }
            else
            {
                erase(edit, true, ctrl);
            }
            break;

        case VK_INSERT:
            if (shift && !ctrl)
            {
                UI_edit_paste(edit);
            }
            break;
    }
}

void UI_edit_char_event(UI_Edit *edit, char c, bool pressed, bool shift, bool ctrl, bool alt)
{
    (void)shift;

    if (!pressed)
    {
        return;
    }

    reset_caret_blink();

    if ((unsigned char)c < 32 || c == 127)
    {
        if (skip_control_char)
        {
            skip_control_char = false;
            return;
        }

        switch (c)
        {
            case 0x01: UI_edit_select_all(edit); break;     // Ctrl+A
            case 0x03: UI_edit_copy(edit); break;           // Ctrl+C
            case 0x16: UI_edit_paste(edit); break;          // Ctrl+V
            case 0x18: UI_edit_cut(edit); break;            // Ctrl+X
            case 0x1a: UI_edit_undo(edit); break;           // Ctrl+Z
        }

        return;
    }

    skip_control_char = false;

    if ((ctrl && !alt) || !is_editable(edit) || !UI_text_is_valid_char(c))
    {
        return;
    }

    clamp_carets(edit);

    if (free_room(edit) <= 0)
    {
        return;
    }

    begin_edit(edit, EDIT_KIND_TYPE);
    insert_text(edit, &c, 1);
    end_edit(edit);
}
