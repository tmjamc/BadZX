#ifndef U_UI_EDIT_H
#define U_UI_EDIT_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

#define UI_EDIT_DISABLED    0x0001
#define UI_EDIT_READ_ONLY   0x0002

#define UI_EDIT_MAX_LENGTH  780 // Bytes: the names of the files have up to 255 characters, of up to 3 bytes for each one of UTF-16

typedef struct
{
    char* text; // Of the caller, with room for max_length bytes and the final 0
    float width;
    float height;
    uint16_t flags;
    int caret_position; // In bytes. -1 before it's used: at the end, with all the text selected
    int caret_start; // The other end of the selection, or the same as caret_position
    float offset_x; // The scroll of a text longer than the box: 0 or negative
    float clicked_x; // Where the mouse was pressed, until the next drawing. 0 if it wasn't
    bool has_undo; // There is something in undo_text
    uint8_t last_edit; // Typing or erasing in a row is undone at once
    int last_edit_caret;
    int undo_caret_position;
    int undo_caret_start;
    int max_length; // Bytes, up to UI_EDIT_MAX_LENGTH, which is also the one of 0
    void(*on_accept)(void); // RETURN, in a window that isn't modal, where it's the one of the window
    void(*on_change)(void); // After typing or pasting
    bool(*on_key)(uint8_t key); // Returns true if it has used the key
    char undo_text[UI_EDIT_MAX_LENGTH + 1];
} UI_Edit;

bool UI_edit_render(const UI_Window* parent_window, UI_Edit* edit, float* x, float* y); // Returns true if the mouse is over it. Doesn't move x nor y
// For the text that is being edited, UI_active_editor: the keys that move the caret or edit, and the characters
void UI_edit_key_event(UI_Edit* edit, uint8_t key, bool pressed, bool shift, bool ctrl, bool alt);
void UI_edit_char_event(UI_Edit* edit, uint32_t c, bool pressed, bool shift, bool ctrl, bool alt);
void UI_edit_paste_event(UI_Edit* edit, const char* text);
bool UI_edit_has_selection(const UI_Edit* edit);
void UI_edit_select_all(UI_Edit* edit);
void UI_edit_copy(UI_Edit* edit); // Does nothing without a selection, as the next one
void UI_edit_cut(UI_Edit* edit);
// Asks for the clipboard: the text arrives a moment later, with UI_edit_paste_event
void UI_edit_paste(UI_Edit* edit);
void UI_edit_undo(UI_Edit* edit); // Only the last change: a second one does it again
bool UI_edit_can_undo(const UI_Edit* edit);

#endif
