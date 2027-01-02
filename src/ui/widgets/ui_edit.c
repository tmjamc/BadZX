#include "ui_edit.h"

#include <stdlib.h>
#include <string.h>
#include "platform.h"
#include "code_page.h"
#include "keyboard.h"
#include "app.h"
#include "ui_main.h"
#include "ui_focus.h"
#include "ui_rect.h"
#include "ui_text.h"
#include "ui_line.h"
#include "ui_theme.h"
#include "glad/gl.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define UI_CARET_BLINK_TICKS      PLATFORM_TICKS_PER_SECOND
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

static int64_t idle_tick = 0;
static int64_t current_tick = 0;

static bool dragging = false;
static UI_Edit* drag_edit = NULL;
static DragMode drag_mode = DRAG_CHARACTERS;
static int drag_anchor_start = 0;
static int drag_anchor_end = 0;

static UI_Edit* last_click_edit = NULL;
static int64_t last_click_tick = 0;
static int last_click_x = 0;
static int last_click_y = 0;
static int click_count = 0;

static bool skip_control_char = false;

static UI_Edit* pasting_edit = NULL;

#pragma region Characters and carets
static int text_length(const UI_Edit* edit)
{
    return (int)strlen(edit->text);
}

// The positions are in bytes, and a character can have up to 4
static int next_character(const UI_Edit* edit, int pos)
{
    uint8_t character;
    return edit->text[pos] != '\0' ? pos + (int)Code_page_read_character(edit->text + pos, &character) : pos;
}

// If the position is inside a character, returns its start
static int character_start(const UI_Edit* edit, int pos)
{
    for (int start = pos - 1; start >= 0 && start > pos - CODE_PAGE_UTF8_MAX_LENGTH; start--)
    {
        if (next_character(edit, start) > pos)
        {
            return start;
        }
    }

    return pos;
}

static int previous_character(const UI_Edit* edit, int pos)
{
    return pos > 0 ? character_start(edit, pos - 1) : 0;
}

static bool is_editable(const UI_Edit* edit)
{
    return (edit->flags & (UI_EDIT_DISABLED | UI_EDIT_READ_ONLY)) == 0;
}

static void reset_caret_blink(void)
{
    idle_tick = current_tick + UI_CARET_DELAY_TICKS;
}

static void clamp_carets(UI_Edit* edit)
{
    const int len = text_length(edit);

    // -1 is all the text selected. A key can arrive before the first drawing
    if (edit->caret_position < 0)
    {
        edit->caret_position = len;
        edit->caret_start = 0;
        edit->last_edit = EDIT_KIND_NONE;
    }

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

    // The text could have changed
    edit->caret_position = character_start(edit, edit->caret_position);
    edit->caret_start = character_start(edit, edit->caret_start);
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
    return count <= 0 ? 0.0f : (float)UI_text_width_count(edit->text, (uint16_t)count, (uint16_t)-1);
}

// The character under x, or the length of the text after the last one
static int character_index_at(const UI_Edit* edit, float x)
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

    return previous_character(edit, (int)UI_text_width_count(edit->text, (uint16_t)-1, (uint16_t)(x + 1.0f)));
}

// The closest side of the character under x
static int caret_index_at(const UI_Edit* edit, float x)
{
    const int start = character_index_at(edit, x);
    const int end = next_character(edit, start);
    const float left = width_of(edit, start);
    const float right = width_of(edit, end);

    return x - left >= (right - left) * 0.5f ? end : start;
}
#pragma endregion

#pragma region Words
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
#pragma endregion

#pragma region Changing the text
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

    const int max_length = edit->max_length != 0 ? edit->max_length : UI_EDIT_MAX_LENGTH;
    return max_length - (text_length(edit) - (end - start));
}

static int insert_text(UI_Edit* edit, const char* s, int count)
{
    const int room = free_room(edit);

    if (count > room)
    {
        // Only whole characters
        int length = 0;
        int next = 0;
        while (next <= room)
        {
            uint8_t character;
            length = next;
            next += (int)Code_page_read_character(s + next, &character);
        }
        count = length;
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
#pragma endregion

#pragma region Selection, clipboard and undo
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
        App_copy_text(edit->text + start, (size_t)(end - start));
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

// The text arrives a moment later, with UI_edit_paste_event
void UI_edit_paste(UI_Edit* edit)
{
    if (is_editable(edit))
    {
        pasting_edit = edit;
        App_paste_text();
    }
}

void UI_edit_paste_event(UI_Edit* edit, const char* text)
{
    // Another text box was activated meanwhile
    if (edit != pasting_edit || !is_editable(edit))
    {
        return;
    }

    clamp_carets(edit);

    const int count = (int)strlen(text);

    if (count > 0 && free_room(edit) > 0)
    {
        begin_edit(edit, EDIT_KIND_OTHER);
        insert_text(edit, text, count);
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
#pragma endregion

#pragma region Mouse
static void mouse_pressed(UI_Edit* edit, float x)
{
    const int64_t now = Platform_get_ticks();

    const int mouse_x = (int)UI_mouse_x;
    const int mouse_y = (int)UI_mouse_y;

    const bool repeated = last_click_edit == edit && Platform_is_double_click(now - last_click_tick, mouse_x - last_click_x, mouse_y - last_click_y);

    click_count = repeated ? (click_count % 3) + 1 : 1;
    last_click_edit = edit;
    last_click_tick = now;
    last_click_x = mouse_x;
    last_click_y = mouse_y;

    edit->last_edit = EDIT_KIND_NONE;
    drag_mode = DRAG_CHARACTERS;

    if (click_count == 2)
    {
        word_range_at(edit, character_index_at(edit, x), &drag_anchor_start, &drag_anchor_end);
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
        const int pos = caret_index_at(edit, x);

        if (!UI_key_pressed[KEYBOARD_KEY_SHIFT])
        {
            edit->caret_start = pos;
        }

        edit->caret_position = pos;
    }
}

static void mouse_dragged(UI_Edit* edit, float x)
{
    if (drag_mode == DRAG_CHARACTERS)
    {
        edit->caret_position = caret_index_at(edit, x);
    }
    else if (drag_mode == DRAG_WORDS)
    {
        int start, end;
        word_range_at(edit, character_index_at(edit, x), &start, &end);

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

// x: where the text starts
static void process_mouse(UI_Edit* edit, float x)
{
    if (dragging && drag_edit == edit)
    {
        edit->clicked_x = (float)UI_mouse_x;
    }

    if (edit->clicked_x != 0.0f)
    {
        const float text_x = edit->clicked_x - x - edit->offset_x;

        if (dragging && drag_edit == edit)
        {
            mouse_dragged(edit, text_x);
        }
        else
        {
            mouse_pressed(edit, text_x);
        }

        edit->clicked_x = 0.0f;
        reset_caret_blink();
    }
}
#pragma endregion

#pragma region Drawing
static void scroll_to_caret(UI_Edit* edit, float caret_x)
{
    const float view_width = edit->width - 12.0f;
    const float text_width = width_of(edit, text_length(edit));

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
}

static void render_edited_text(UI_Edit* edit, float x, float y)
{
    clamp_carets(edit);

    process_mouse(edit, x);

    const float caret_x = width_of(edit, edit->caret_position) + 1.0f;
    const float caret_start_x = edit->caret_start == edit->caret_position ? caret_x : width_of(edit, edit->caret_start) + 1.0f;

    scroll_to_caret(edit, caret_x);

    if (caret_start_x < caret_x)
    {
        UI_rect_fill(x + caret_start_x + edit->offset_x, y - 2, caret_x - caret_start_x, edit->height - 6.0f, 0.0f, UI_theme_current->EDIT_SELECTION_BACKGROUND_COLOR);
    }
    else if (caret_start_x > caret_x)
    {
        UI_rect_fill(x + caret_x + edit->offset_x, y - 2, caret_start_x - caret_x, edit->height - 6.0f, 0.0f, UI_theme_current->EDIT_SELECTION_BACKGROUND_COLOR);
    }

    UI_text_render(edit->text, x + edit->offset_x, y, UI_theme_current->CONTROLS_TEXT_COLOR);

    current_tick = Platform_get_ticks();

    if (current_tick < idle_tick || ((current_tick - idle_tick) % UI_CARET_BLINK_TICKS) > UI_CARET_BLINK_TICKS_HALF)
    {
        UI_line_render(x + caret_x + edit->offset_x, y - 2, x + caret_x + edit->offset_x, y + edit->height - 8.0f, UI_theme_current->EDIT_CARET_COLOR);
    }
}

bool UI_edit_render(const UI_Window* parent_window, UI_Edit* edit, float* x, float* y)
{
    if (dragging && !UI_mouse_button_pressed[0])
    {
        dragging = false;
        drag_edit = NULL;
    }

    const bool hover = ~edit->flags & UI_EDIT_DISABLED && UI_is_mouse_over(parent_window, *x, *y, edit->width, edit->height);

    const float* border_color = hover || UI_active_editor == edit ? UI_theme_current->CONTROLS_HOVER_BACKGROUND_COLOR : UI_theme_current->CONTROLS_BORDER_COLOR;
    UI_rect_render(*x, *y, edit->width, edit->height, UI_theme_current->CONTROLS_ROUND_CORNER_SIZE, 0.0f, UI_theme_current->CONTROLS_BORDER_WIDTH, UI_theme_current->WINDOW_BACKGROUND_COLOR, UI_THEME_COLOR_TRANSPARENT, border_color, false);

    *x += EDIT_MARGIN_X;
    *y += EDIT_MARGIN_Y;

    UI_set_scissor(*x, *y + 4.0f, edit->width - 12.0f, edit->height - 4.0f);

    if (UI_active_editor == edit)
    {
        render_edited_text(edit, *x, *y);
    }
    else
    {
        edit->offset_x = 0.0f;
        UI_text_render(edit->text, *x, *y, UI_theme_current->CONTROLS_TEXT_COLOR);
    }

    *x -= EDIT_MARGIN_X;
    *y -= EDIT_MARGIN_Y;

    glDisable(GL_SCISSOR_TEST);

    UI_focus_add(parent_window, &(UI_FocusControl){ .enabled = is_editable(edit), .is_text = true, .sender = edit }, *x, *y, edit->width, edit->height);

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
#pragma endregion

#pragma region Keyboard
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
        start = by_word ? previous_word(edit, end) : previous_character(edit, end);
        begin_edit(edit, by_word ? EDIT_KIND_OTHER : EDIT_KIND_BACKSPACE);
    }
    else
    {
        if (edit->caret_position >= text_length(edit))
        {
            return;
        }

        start = edit->caret_position;
        end = by_word ? next_word(edit, start) : next_character(edit, start);
        begin_edit(edit, by_word ? EDIT_KIND_OTHER : EDIT_KIND_DELETE);
    }

    delete_range(edit, start, end);
    end_edit(edit);
}

void UI_edit_key_event(UI_Edit* edit, uint8_t key, bool pressed, bool shift, bool ctrl, bool alt)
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
            case KEYBOARD_KEY_INSERT: UI_edit_copy(edit); return;
        }
    }

    const int len = text_length(edit);

    switch (key)
    {
        case KEYBOARD_KEY_LEFT:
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
                move_caret(edit, previous_character(edit, edit->caret_position), shift);
            }
            break;

        case KEYBOARD_KEY_RIGHT:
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
                move_caret(edit, next_character(edit, edit->caret_position), shift);
            }
            break;

        case KEYBOARD_KEY_HOME:
            move_caret(edit, 0, shift);
            break;

        case KEYBOARD_KEY_END:
            move_caret(edit, len, shift);
            break;

        case KEYBOARD_KEY_DELETE:
            if (shift && !ctrl)
            {
                UI_edit_cut(edit);
            }
            else
            {
                erase(edit, false, ctrl);
            }
            break;

        case KEYBOARD_KEY_BACKSPACE:
            if (alt && !ctrl && !shift)
            {
                UI_edit_undo(edit);
            }
            else
            {
                erase(edit, true, ctrl);
            }
            break;

        case KEYBOARD_KEY_INSERT:
            if (shift && !ctrl)
            {
                UI_edit_paste(edit);
            }
            break;
    }
}

void UI_edit_char_event(UI_Edit* edit, uint32_t c, bool pressed, bool shift, bool ctrl, bool alt)
{
    (void)shift;

    if (!pressed)
    {
        return;
    }

    reset_caret_blink();

    if (c < 32 || c == 127)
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

    char text[CODE_PAGE_UTF8_MAX_LENGTH];
    const int length = (int)Code_page_write_utf8(c, text);
    if (free_room(edit) < length)
    {
        return;
    }

    begin_edit(edit, EDIT_KIND_TYPE);
    insert_text(edit, text, length);
    end_edit(edit);
}
#pragma endregion
