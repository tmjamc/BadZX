#ifndef UI_TEXT_GLYPHS_H
#define UI_TEXT_GLYPHS_H

// The tables of the fonts at 100 % and of the icons, for ui_text.c. The ones of the fonts at double size and of the fixed width one are in
// texture_fonts_2x.h, made by the atlas builder

#include <stdint.h>

#define UI_TEXT_FONT_LETTERS_COUNT 3 // All but the icons

typedef enum
{
    UI_TEXT_FONT_ID_NORMAL = 0,
    UI_TEXT_FONT_ID_SMALL  = 1,
    UI_TEXT_FONT_ID_MONO   = 2,
    UI_TEXT_FONT_ID_ICONS  = 3,
    UI_TEXT_FONT_ID_COUNT
} UI_TextFont;

typedef struct
{
    float x;
    float y;
    float width;
    float height;
    float x_offset;
    float y_offset;
    float x_advance;
} UI_TextGlyph;

typedef struct
{
    uint8_t first;
    uint8_t second;
    int8_t amount;
} UI_TextKerning;

// By the code of the character. Its position is the one inside the picture of its font
extern const UI_TextGlyph UI_text_glyphs_large[256];
extern const UI_TextGlyph UI_text_glyphs_small[256];
extern const UI_TextGlyph UI_text_glyphs_icons[256]; // In the texture

extern const UI_TextKerning* const UI_text_kernings[UI_TEXT_FONT_LETTERS_COUNT];
extern const int UI_text_kerning_counts[UI_TEXT_FONT_LETTERS_COUNT];

#endif
