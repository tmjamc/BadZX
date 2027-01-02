#ifndef UI_TEXT_H
#define UI_TEXT_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define UI_TEXT_FONT_NORMAL "\x01"
#define UI_TEXT_FONT_SMALL  "\x02"
#define UI_TEXT_FONT_ICONS  "\x03"
#define UI_TEXT_DIM         "\x04"
#define UI_TEXT_FONT_MONO   "\x05" // Fixed width: 8 units per character
#define UI_TEXT_DETAIL      "\n" UI_TEXT_DIM // Starts the dim detail line of a notification

#define UI_TEXT_ICON_CHECKMARK            UI_TEXT_FONT_ICONS "\x07" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FULL_SCREEN          UI_TEXT_FONT_ICONS "\x08" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FOLDER_OPEN          UI_TEXT_FONT_ICONS "\x09" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_WINDOWED             UI_TEXT_FONT_ICONS "\x0b" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_CROSS                UI_TEXT_FONT_ICONS "\x0c" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_RAINBOW              UI_TEXT_FONT_ICONS "\x0d" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_PAUSE                UI_TEXT_FONT_ICONS "\x0e" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_PLAY                 UI_TEXT_FONT_ICONS "\x0f" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_PREVIOUS_FRAME       UI_TEXT_FONT_ICONS "\x10" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_RESIZE_CORNER        UI_TEXT_FONT_ICONS "\x11" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_MOUSE_CURSOR_RESIZE  UI_TEXT_FONT_ICONS "\x12" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_GIGA_OFF             UI_TEXT_FONT_ICONS "\x13" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_MOUSE_CURSOR_POINTER UI_TEXT_FONT_ICONS "\x14" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_SELECT_MODEL_RESET   UI_TEXT_FONT_ICONS "\x15" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_GIGA_LOW             UI_TEXT_FONT_ICONS "\x16" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_GIGA_HIGH            UI_TEXT_FONT_ICONS "\x17" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_TAPE                 UI_TEXT_FONT_ICONS "\x18" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FLOPPY               UI_TEXT_FONT_ICONS "\x19" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_PIN_OFF              UI_TEXT_FONT_ICONS "\x1a" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_PIN_ON               UI_TEXT_FONT_ICONS "\x1b" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_DISPLAY              UI_TEXT_FONT_ICONS "\x1c" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_VERTICAL_MARK        UI_TEXT_FONT_ICONS "\x1d" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_HORIZONTAL_MARK      UI_TEXT_FONT_ICONS "\x1e" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_NEXT_FRAME           UI_TEXT_FONT_ICONS "\x1f" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_STOP                 UI_TEXT_FONT_ICONS "\x21" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_REWIND               UI_TEXT_FONT_ICONS "\x22" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_HARD_DISK            UI_TEXT_FONT_ICONS "\x23" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_USB_STICK            UI_TEXT_FONT_ICONS "\x24" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_MEMORY               UI_TEXT_FONT_ICONS "\x25" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_CD_DVD               UI_TEXT_FONT_ICONS "\x26" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_LINK                 UI_TEXT_FONT_ICONS "\x27" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_CLOSED_FOLDER        UI_TEXT_FONT_ICONS "\x28" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_EJECT                UI_TEXT_FONT_ICONS "\x29" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_ENTER_UP             UI_TEXT_FONT_ICONS "\x2a" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_REFRESH              UI_TEXT_FONT_ICONS "\x2b" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_UI_DETACH            UI_TEXT_FONT_ICONS "\x2c" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_UI_ATTACH            UI_TEXT_FONT_ICONS "\x2d" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_MOUSE_CURSOR_TEXT    UI_TEXT_FONT_ICONS "\x2e" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_JOYSTICK             UI_TEXT_FONT_ICONS "\x2f" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_LARGE_RIGHT_ARROW    UI_TEXT_FONT_ICONS "\x30" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FLASH                UI_TEXT_FONT_ICONS "\x31" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FLOPPY_3_INCH        UI_TEXT_FONT_ICONS "\x32" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_WARNING              UI_TEXT_FONT_ICONS "\x33" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_SPEAKER              UI_TEXT_FONT_ICONS "\x34" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FOLDER_ZIP           UI_TEXT_FONT_ICONS "\x35" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_KEYBOARD             UI_TEXT_FONT_ICONS "\x36" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_UP_ARROW             UI_TEXT_FONT_ICONS "\x37" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_DOWN_ARROW           UI_TEXT_FONT_ICONS "\x38" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_RECORD               UI_TEXT_FONT_ICONS "\x39" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_BOOKMARK             UI_TEXT_FONT_ICONS "\x3a" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_NEW                  UI_TEXT_FONT_ICONS "\x3b" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_SAVE                 UI_TEXT_FONT_ICONS "\x3c" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_SETTINGS             UI_TEXT_FONT_ICONS "\x3d" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_PULSE                UI_TEXT_FONT_ICONS "\x3e" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_FORWARD              UI_TEXT_FONT_ICONS "\x3f" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_UNDO                 UI_TEXT_FONT_ICONS "\x40" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_SEARCH               UI_TEXT_FONT_ICONS "\x41" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_EDIT                 UI_TEXT_FONT_ICONS "\x42" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_STEP_INTO            UI_TEXT_FONT_ICONS "\x43" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_STEP_OVER            UI_TEXT_FONT_ICONS "\x44" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_STEP_OUT             UI_TEXT_FONT_ICONS "\x45" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_ADD                  UI_TEXT_FONT_ICONS "\x46" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_MY_LOCATION          UI_TEXT_FONT_ICONS "\x47" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_STEP_BACK            UI_TEXT_FONT_ICONS "\x48" UI_TEXT_FONT_NORMAL
#define UI_TEXT_ICON_RIGHT_ARROW          UI_TEXT_FONT_ICONS "\x49" UI_TEXT_FONT_NORMAL

// The texts are UTF-8. The fonts only have the characters of cp1252: the others are drawn as a similar one, or ?

void UI_text_init(void);
void UI_text_clean_up(void);
uint8_t* UI_text_load_image(int resource_id, int* width, int* height); // RGBA of a PNG resource, or NULL. Released with free
uint8_t* UI_text_decode_image(const uint8_t* data, size_t length, int* width, int* height); // The same with a .png or .gif in memory
void UI_text_render(const char* text, float x, float y, const float rgba[4]);
void UI_text_render_mono(const char* text, float x, float y, const float rgba[4]); // Fixed width, for short texts
void UI_text_render_trim(const char* text, float x, float y, const float rgba[4], float text_trim_width);
// Draws the part of the texture atlas at (src_x, src_y) at (x, y), at its own size, multiplied by rgba
void UI_text_render_image(float src_x, float src_y, float width, float height, float x, float y, const float rgba[4]);
// Draws a whole OpenGL texture in a rectangle, multiplied by rgba
void UI_text_render_texture(unsigned int texture_id, float x, float y, float width, float height, const float rgba[4]);
float UI_text_line_height(void);
float UI_text_width(const char* text);
float UI_text_height(const char* text);
// The width of the first count bytes, or with a length, the bytes of the characters that reach it
uint16_t UI_text_width_count(const char* text, uint16_t count, uint16_t length);
bool UI_text_is_valid_char(uint32_t c); // Unicode. Not a control character, nor one drawn as nothing
void UI_text_set_font(const char* font);

#endif
