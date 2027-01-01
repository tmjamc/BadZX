#include "ui_text.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include "glad/gl.h"
#include "resources.h"
#include "texture_atlas.h"
#include "texture_fonts_2x.h"
#define STBI_ONLY_GIF // Besides the .png, for the screens of the games
#include "stb_image.h"
#include "shaders.h"
#include "textures.h"
#include "ui_theme.h"
#include "ui_main.h"
#include "settings.h"
#include "file.h"
#include "code_page.h"
#include "ui_uniform.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define VERTS_PER_GLYPH           6
#define SCRATCH_GLYPHS            2048
#define RING_VERTS                (64 * 1024)
#define TEXT_FONT_COUNT           3 // All but the icons
#define MONO_ADVANCE              8.0f
#define MONO_BASELINE             15.0f
#define MONO_TEXT_SIZE            96
#define TEXTURE_2X_PIXELS         2.0f // Pixels of texture_2x.png per unit
#define IMAGE_SIZE_MAX            2048 // Of an image that doesn't come with BadZX

typedef enum
{
    FONT_NORMAL = 0,
    FONT_SMALL  = 1,
    FONT_MONO   = 2,
    FONT_ICONS  = 3,
    FONT_COUNT
} Font;

typedef struct
{
    float x;
    float y;
    float width;
    float height;
    float x_offset;
    float y_offset;
    float x_advance;
} Glyph;

typedef struct
{
    uint8_t first;
    uint8_t second;
    int8_t amount;
} Kerning;

typedef struct
{
    float x;
    float y;
    float s;
    float t;
} GlyphVertex;

typedef struct
{
    float s0;
    float t0;
    float s1;
    float t1;
} GlyphUV;

static GLint u_screen_size        = -1;
static float cached_resolution[2] = { -1.0f, -1.0f };
static GLsizei ring_head          = 0;
static GlyphVertex scratch[SCRATCH_GLYPHS * VERTS_PER_GLYPH];
static GlyphUV glyph_uv[FONT_COUNT][256];
static GlyphUV glyph_uv_2x[TEXT_FONT_COUNT][256];
static int8_t kerning_table[TEXT_FONT_COUNT][256][256];

static GLuint texture             = 0;
static GLuint texture_2x          = 0; // For the scales other than 100 %, loaded the first time it's needed
static GLuint shader_id           = 0;
static GLuint VAO                 = 0;
static GLuint VBO                 = 0;
static float texture_width;
static float texture_height;
static GLint u_text_rgba          = -1;
static float cached_text_rgba[4]  = { -1.0f, -1.0f, -1.0f, -1.0f };

static const float font_space_width[FONT_COUNT] = { 4.0f, 3.0f, MONO_ADVANCE, 0.0f };
static const float font_line_height[FONT_COUNT] = { 24.0f, 19.0f, 20.0f, 20.0f };

// From the top of the line to the baseline
static const float font_baseline[TEXT_FONT_COUNT] = { 18.0f, 17.0f, MONO_BASELINE };

static Font current_font = FONT_NORMAL;

static const Glyph glyphs_large[] =
{
    /*    00 */ { 0 },                          // EOS
    /*    01 */ { 0 },                          // NORMAL FONT
    /*    02 */ { 0 },                          // SMALL FONT
    /*    03 */ { 0 },
    /*    04 */ { 0 },
    /*    05 */ { 0 },
    /*    06 */ { 0 },                          // ICONS FONT
    /*    07 */ { 0 },
    /*    08 */ { 0 },
    /*    09 */ { 0 },
    /*    0a */ { 0 },                          // LF
    /*    0b */ { 0 },
    /*    0c */ { 0 },
    /*    0d */ { 0 },
    /*    0e */ { 0 },
    /*    0f */ { 0 },
    /*    10 */ { 0 },
    /*    11 */ { 0 },
    /*    12 */ { 0 },
    /*    13 */ { 0 },
    /*    14 */ { 0 },
    /*    15 */ { 0 },
    /*    16 */ { 0 },
    /*    17 */ { 0 },
    /*    18 */ { 0 },
    /*    19 */ { 0 },
    /*    1a */ { 0 },
    /*    1b */ { 0 },
    /*    1c */ { 0 },
    /*    1d */ { 0 },
    /*    1e */ { 0 },
    /*    1f */ { 0 },
    /*    20 */ { 0, 0, 0, 0, 0, 0, 1 },
    /* !  21 */ { 385, 0, 3, 13, 1, 6, 4 },
    /* "  22 */ { 499, 17, 4, 5, 1, 6, 6 },
    /* #  23 */ { 188, 17, 10, 11, 0, 6, 9 },
    /* $  24 */ { 52, 0, 8, 15, 0, 5, 8 },
    /* %  25 */ { 388, 0, 13, 13, 0, 6, 13 },
    /* &  26 */ { 401, 0, 13, 13, 0, 6, 12 },
    /* '  27 */ { 503, 17, 2, 5, 1, 6, 3 },
    /* (  28 */ { 266, 0, 4, 14, 1, 7, 4 },
    /* )  29 */ { 270, 0, 4, 14, 0, 7, 4 },
    /* *  2a */ { 438, 17, 6, 7, 0, 6, 6 },
    /* +  2b */ { 333, 17, 9, 8, 1, 9, 10 },
    /* ,  2c */ { 562, 17, 3, 4, 0, 16, 3 },
    /* -  2d */ { 622, 17, 5, 2, 1, 13, 6 },
    /* .  2e */ { 579, 17, 3, 3, 0, 16, 3 },
    /* /  2f */ { 274, 0, 7, 14, 0, 6, 6 },
    /* 0  30 */ { 414, 0, 8, 13, 0, 6, 8 },
    /* 1  31 */ { 797, 0, 5, 12, 1, 6, 8 },
    /* 2  32 */ { 802, 0, 8, 12, 0, 6, 8 },
    /* 3  33 */ { 422, 0, 7, 13, 1, 6, 8 },
    /* 4  34 */ { 810, 0, 9, 12, 0, 6, 8 },
    /* 5  35 */ { 429, 0, 7, 13, 1, 6, 8 },
    /* 6  36 */ { 436, 0, 8, 13, 0, 6, 8 },
    /* 7  37 */ { 819, 0, 8, 12, 0, 6, 8 },
    /* 8  38 */ { 444, 0, 8, 13, 0, 6, 8 },
    /* 9  39 */ { 452, 0, 8, 13, 0, 6, 8 },
    /* :  3a */ { 236, 17, 3, 9, 0, 10, 3 },
    /* ;  3b */ { 198, 17, 3, 11, 0, 9, 3 },
    /* <  3c */ { 342, 17, 7, 8, 2, 9, 10 },
    /* =  3d */ { 505, 17, 9, 5, 1, 11, 10 },
    /* >  3e */ { 349, 17, 7, 8, 2, 9, 10 },
    /* ?  3f */ { 460, 0, 6, 13, 1, 6, 7 },
    /* @  40 */ { 281, 0, 13, 14, 1, 7, 15 },
    /* A  41 */ { 827, 0, 11, 12, 0, 6, 10 },
    /* B  42 */ { 838, 0, 8, 12, 1, 6, 9 },
    /* C  43 */ { 466, 0, 10, 13, 0, 6, 9 },
    /* D  44 */ { 846, 0, 10, 12, 1, 6, 11 },
    /* E  45 */ { 856, 0, 7, 12, 1, 6, 8 },
    /* F  46 */ { 863, 0, 7, 12, 1, 6, 7 },
    /* G  47 */ { 476, 0, 10, 13, 0, 6, 10 },
    /* H  48 */ { 870, 0, 9, 12, 1, 6, 11 },
    /* I  49 */ { 879, 0, 2, 12, 1, 6, 4 },
    /* J  4a */ { 4, 0, 5, 16, 0, 6, 5 },
    /* K  4b */ { 881, 0, 9, 12, 1, 6, 9 },
    /* L  4c */ { 890, 0, 7, 12, 1, 6, 7 },
    /* M  4d */ { 897, 0, 12, 12, 1, 6, 14 },
    /* N  4e */ { 909, 0, 10, 12, 1, 6, 11 },
    /* O  4f */ { 486, 0, 12, 13, 0, 6, 12 },
    /* P  50 */ { 919, 0, 8, 12, 1, 6, 8 },
    /* Q  51 */ { 60, 0, 12, 15, 0, 6, 12 },
    /* R  52 */ { 927, 0, 9, 12, 1, 6, 9 },
    /* S  53 */ { 936, 0, 8, 12, 0, 6, 8 },
    /* T  54 */ { 944, 0, 9, 12, 0, 6, 8 },
    /* U  55 */ { 498, 0, 9, 13, 1, 6, 10 },
    /* V  56 */ { 953, 0, 10, 12, 0, 6, 9 },
    /* W  57 */ { 963, 0, 15, 12, 0, 6, 14 },
    /* X  58 */ { 978, 0, 10, 12, 0, 6, 9 },
    /* Y  59 */ { 988, 0, 9, 12, 0, 6, 8 },
    /* Z  5a */ { 997, 0, 9, 12, 0, 6, 9 },
    /* [  5b */ { 72, 0, 4, 15, 1, 6, 4 },
    /* \  5c */ { 294, 0, 8, 14, -1, 6, 6 },
    /* ]  5d */ { 76, 0, 4, 15, 0, 6, 4 },
    /* ^  5e */ { 356, 17, 9, 8, 1, 6, 10 },
    /* _  5f */ { 627, 17, 7, 2, 0, 19, 6 },
    /* `  60 */ { 582, 17, 4, 3, 0, 6, 4 },
    /* a  61 */ { 239, 17, 8, 9, 0, 10, 8 },
    /* b  62 */ { 507, 0, 8, 13, 1, 6, 9 },
    /* c  63 */ { 247, 17, 8, 9, 0, 10, 7 },
    /* d  64 */ { 515, 0, 9, 13, 0, 6, 9 },
    /* e  65 */ { 255, 17, 8, 9, 0, 10, 8 },
    /* f  66 */ { 1006, 0, 6, 12, 0, 6, 5 },
    /* g  67 */ { 1012, 0, 9, 12, 0, 10, 9 },
    /* h  68 */ { 0, 17, 7, 12, 1, 6, 9 },
    /* i  69 */ { 7, 17, 2, 12, 1, 6, 3 },
    /* j  6a */ { 9, 0, 5, 16, -2, 6, 3 },
    /* k  6b */ { 9, 17, 7, 12, 1, 6, 7 },
    /* l  6c */ { 16, 17, 2, 12, 1, 6, 3 },
    /* m  6d */ { 365, 17, 12, 8, 1, 10, 13 },
    /* n  6e */ { 377, 17, 7, 8, 1, 10, 9 },
    /* o  6f */ { 263, 17, 9, 9, 0, 10, 9 },
    /* p  70 */ { 18, 17, 8, 12, 1, 10, 9 },
    /* q  71 */ { 26, 17, 9, 12, 0, 10, 9 },
    /* r  72 */ { 384, 17, 5, 8, 1, 10, 5 },
    /* s  73 */ { 272, 17, 7, 9, 0, 10, 6 },
    /* t  74 */ { 35, 17, 6, 12, 0, 7, 5 },
    /* u  75 */ { 279, 17, 8, 9, 1, 10, 9 },
    /* v  76 */ { 389, 17, 8, 8, 0, 10, 7 },
    /* w  77 */ { 397, 17, 12, 8, 0, 10, 11 },
    /* x  78 */ { 409, 17, 8, 8, 0, 10, 7 },
    /* y  79 */ { 41, 17, 8, 12, 0, 10, 7 },
    /* z  7a */ { 417, 17, 7, 8, 0, 10, 7 },
    /* {  7b */ { 80, 0, 5, 15, 0, 6, 4 },
    /* |  7c */ { 0, 0, 2, 17, 1, 5, 3 },
    /* }  7d */ { 85, 0, 5, 15, 0, 6, 4 },
    /* ~  7e */ { 586, 17, 9, 3, 1, 12, 10 },
    /*    7f */ { 0 },
    /* €  80 */ { 524, 0, 9, 13, 0, 6, 8 },     // 8364
    /*    81 */ { 0 },
    /* ‚  82 */ { 565, 17, 3, 4, 0, 16, 3 },    // 8218
    /* ƒ  83 */ { 90, 0, 8, 15, 0, 6, 8 },      // 402
    /* „  84 */ { 568, 17, 6, 4, 0, 16, 6 },    // 8222
    /* …  85 */ { 595, 17, 10, 3, 1, 16, 11 },  // 8230
    /* †  86 */ { 221, 17, 6, 10, 0, 6, 5 },    // 8224
    /* ‡  87 */ { 201, 17, 6, 11, 0, 6, 5 },    // 8225
    /* ˆ  88 */ { 605, 17, 6, 3, 0, 6, 5 },     // 710
    /* ‰  89 */ { 533, 0, 19, 13, 0, 6, 19 },   // 8240
    /* Š  8a */ { 302, 0, 8, 14, 0, 4, 8 },     // 352
    /* ‹  8b */ { 462, 17, 5, 6, 0, 11, 5 },    // 8249
    /* Œ  8c */ { 552, 0, 15, 13, 0, 6, 14 },   // 338
    /*    8d */ { 0 },
    /* Ž  8e */ { 310, 0, 9, 14, 0, 4, 9 },     // 381
    /*    8f */ { 0 },
    /*    90 */ { 0 },
    /* ‘  91 */ { 514, 17, 3, 5, 0, 6, 3 },     // 8216
    /* ’  92 */ { 517, 17, 3, 5, 0, 6, 3 },     // 8217
    /* “  93 */ { 520, 17, 6, 5, 0, 6, 6 },     // 8220
    /* ”  94 */ { 526, 17, 6, 5, 0, 6, 6 },     // 8221
    /* •  95 */ { 574, 17, 5, 4, 1, 12, 6 },    // 8226
    /* –  96 */ { 634, 17, 8, 2, 0, 13, 7 },    // 8211
    /* —  97 */ { 642, 17, 16, 2, 0, 13, 15 },  // 8212
    /* ˜  98 */ { 611, 17, 6, 3, 0, 6, 5 },     // 732
    /* ™  99 */ { 467, 17, 11, 6, 0, 6, 12 },   // 8482
    /* š  9a */ { 567, 0, 7, 13, 0, 6, 6 },     // 353
    /* ›  9b */ { 478, 17, 5, 6, 0, 11, 5 },    // 8250
    /* œ  9c */ { 287, 17, 15, 9, 0, 10, 14 },  // 339
    /*    9d */ { 0 },
    /* ž  9e */ { 49, 17, 7, 12, 0, 6, 7 },     // 382
    /* Ÿ  9f */ { 319, 0, 9, 14, 0, 4, 8 },     // 376
    /*    a0 */ { 0 },
    /* ¡  a1 */ { 1021, 0, 3, 12, 1, 10, 4 },   // 161
    /* ¢  a2 */ { 56, 17, 7, 12, 1, 8, 8 },     // 162
    /* £  a3 */ { 63, 17, 7, 12, 0, 6, 8 },     // 163
    /* ¤  a4 */ { 424, 17, 9, 8, 0, 9, 8 },     // 164
    /* ¥  a5 */ { 70, 17, 9, 12, 0, 6, 8 },     // 165
    /* ¦  a6 */ { 2, 0, 2, 17, 1, 5, 3 },       // 166
    /* §  a7 */ { 574, 0, 6, 13, 0, 6, 7 },     // 167
    /* ¨  a8 */ { 658, 17, 6, 2, 0, 7, 6 },     // 168
    /* ©  a9 */ { 580, 0, 12, 13, 1, 6, 14 },   // 169
    /* ª  aa */ { 532, 17, 6, 5, -1, 3, 4 },    // 170
    /* «  ab */ { 483, 17, 8, 6, 0, 11, 8 },    // 171
    /* ¬  ac */ { 538, 17, 9, 5, 1, 11, 10 },   // 172
    /*    ad */ { 0 },
    /* ®  ae */ { 592, 0, 12, 13, 1, 6, 14 },
    /* ¯  af */ { 664, 17, 7, 2, 0, 7, 6 },
    /* °  b0 */ { 547, 17, 6, 5, 0, 6, 6 },
    /* ±  b1 */ { 227, 17, 9, 10, 1, 8, 10 },
    /* ²  b2 */ { 444, 17, 6, 7, 0, 4, 5 },
    /* ³  b3 */ { 433, 17, 5, 8, 1, 4, 5 },
    /* ´  b4 */ { 617, 17, 5, 3, 0, 6, 4 },
    /* µ  b5 */ { 207, 17, 8, 11, 1, 10, 9 },
    /* ¶  b6 */ { 79, 17, 7, 12, 0, 6, 7 },
    /* ·  b7 */ { 671, 17, 3, 2, 0, 12, 3 },
    /* ¸  b8 */ { 553, 17, 3, 5, 0, 17, 3 },
    /* ¹  b9 */ { 450, 17, 5, 7, 0, 4, 5 },
    /* º  ba */ { 556, 17, 6, 5, 0, 3, 4 },
    /* »  bb */ { 491, 17, 8, 6, 0, 11, 8 },
    /* ¼  bc */ { 604, 0, 14, 13, 0, 6, 14 },
    /* ½  bd */ { 618, 0, 13, 13, 1, 6, 14 },
    /* ¾  be */ { 631, 0, 13, 13, 1, 6, 15 },
    /* ¿  bf */ { 86, 17, 7, 12, 0, 10, 7 },
    /* À  c0 */ { 98, 0, 11, 15, 0, 3, 10 },
    /* Á  c1 */ { 109, 0, 11, 15, 0, 3, 10 },
    /* Â  c2 */ { 120, 0, 11, 15, 0, 3, 10 },
    /* Ã  c3 */ { 131, 0, 11, 15, 0, 3, 10 },
    /* Ä  c4 */ { 142, 0, 11, 15, 0, 3, 10 },
    /* Å  c5 */ { 153, 0, 11, 15, 0, 3, 10 },
    /* Æ  c6 */ { 93, 17, 14, 12, 0, 6, 13 },
    /* Ç  c7 */ { 14, 0, 10, 16, 0, 6, 9 },
    /* È  c8 */ { 328, 0, 7, 14, 1, 4, 8 },
    /* É  c9 */ { 335, 0, 7, 14, 1, 4, 8 },
    /* Ê  ca */ { 342, 0, 7, 14, 1, 4, 8 },
    /* Ë  cb */ { 349, 0, 7, 14, 1, 4, 8 },
    /* Ì  cc */ { 356, 0, 4, 14, -1, 4, 4 },
    /* Í  cd */ { 360, 0, 4, 14, 1, 4, 4 },
    /* Î  ce */ { 364, 0, 6, 14, -1, 4, 4 },
    /* Ï  cf */ { 370, 0, 6, 14, -1, 4, 4 },
    /* Ð  d0 */ { 107, 17, 11, 12, 0, 6, 11 },
    /* Ñ  d1 */ { 164, 0, 10, 15, 1, 3, 11 },
    /* Ò  d2 */ { 174, 0, 12, 15, 0, 4, 12 },
    /* Ó  d3 */ { 186, 0, 12, 15, 0, 4, 12 },
    /* Ô  d4 */ { 198, 0, 12, 15, 0, 4, 12 },
    /* Õ  d5 */ { 24, 0, 12, 16, 0, 3, 12 },
    /* Ö  d6 */ { 210, 0, 12, 15, 0, 4, 12 },
    /* ×  d7 */ { 455, 17, 7, 7, 2, 10, 10 },
    /* Ø  d8 */ { 644, 0, 12, 13, 0, 6, 12 },
    /* Ù  d9 */ { 222, 0, 9, 15, 1, 4, 10 },
    /* Ú  da */ { 231, 0, 9, 15, 1, 4, 10 },
    /* Û  db */ { 240, 0, 9, 15, 1, 4, 10 },
    /* Ü  dc */ { 249, 0, 9, 15, 1, 4, 10 },
    /* Ý  dd */ { 376, 0, 9, 14, 0, 4, 8 },
    /* Þ  de */ { 118, 17, 8, 12, 1, 6, 8 },
    /* ß  df */ { 656, 0, 8, 13, 1, 6, 8 },
    /* à  e0 */ { 664, 0, 8, 13, 0, 6, 8 },
    /* á  e1 */ { 672, 0, 8, 13, 0, 6, 8 },
    /* â  e2 */ { 680, 0, 8, 13, 0, 6, 8 },
    /* ã  e3 */ { 688, 0, 8, 13, 0, 6, 8 },
    /* ä  e4 */ { 126, 17, 8, 12, 0, 7, 8 },
    /* å  e5 */ { 696, 0, 8, 13, 0, 6, 8 },
    /* æ  e6 */ { 302, 17, 13, 9, 0, 10, 13 },
    /* ç  e7 */ { 134, 17, 8, 12, 0, 10, 7 },
    /* è  e8 */ { 704, 0, 8, 13, 0, 6, 8 },
    /* é  e9 */ { 712, 0, 8, 13, 0, 6, 8 },
    /* ê  ea */ { 720, 0, 8, 13, 0, 6, 8 },
    /* ë  eb */ { 142, 17, 8, 12, 0, 7, 8 },
    /* ì  ec */ { 150, 17, 4, 12, -1, 6, 3 },
    /* í  ed */ { 154, 17, 4, 12, 1, 6, 3 },
    /* î  ee */ { 158, 17, 6, 12, -1, 6, 3 },
    /* ï  ef */ { 215, 17, 6, 11, -1, 7, 3 },
    /* ð  f0 */ { 728, 0, 9, 13, 0, 6, 8 },
    /* ñ  f1 */ { 164, 17, 7, 12, 1, 6, 9 },
    /* ò  f2 */ { 737, 0, 9, 13, 0, 6, 9 },
    /* ó  f3 */ { 746, 0, 9, 13, 0, 6, 9 },
    /* ô  f4 */ { 755, 0, 9, 13, 0, 6, 9 },
    /* õ  f5 */ { 764, 0, 9, 13, 0, 6, 9 },
    /* ö  f6 */ { 171, 17, 9, 12, 0, 7, 9 },
    /* ÷  f7 */ { 315, 17, 9, 9, 1, 9, 10 },
    /* ø  f8 */ { 324, 17, 9, 9, 0, 10, 9 },
    /* ù  f9 */ { 773, 0, 8, 13, 1, 6, 9 },
    /* ú  fa */ { 781, 0, 8, 13, 1, 6, 9 },
    /* û  fb */ { 789, 0, 8, 13, 1, 6, 9 },
    /* ü  fc */ { 180, 17, 8, 12, 1, 7, 9 },
    /* ý  fd */ { 36, 0, 8, 16, 0, 6, 7 },
    /* þ  fe */ { 44, 0, 8, 16, 1, 6, 9 },
    /* ÿ  ff */ { 258, 0, 8, 15, 0, 7, 7 }
};

static const Glyph glyphs_small[] =
{
    /*    00 */ { 0 },                          // EOS
    /*    01 */ { 0 },                          // NORMAL FONT
    /*    02 */ { 0 },                          // SMALL FONT
    /*    03 */ { 0 },
    /*    04 */ { 0 },
    /*    05 */ { 0 },
    /*    06 */ { 0 },                          // ICONS FONT
    /*    07 */ { 0 },
    /*    08 */ { 0 },
    /*    09 */ { 0 },
    /*    0a */ { 0 },                          // LF
    /*    0b */ { 0 },
    /*    0c */ { 0 },
    /*    0d */ { 0 },
    /*    0e */ { 0 },
    /*    0f */ { 0 },
    /*    10 */ { 0 },
    /*    11 */ { 0 },
    /*    12 */ { 0 },
    /*    13 */ { 0 },
    /*    14 */ { 0 },
    /*    15 */ { 0 },
    /*    16 */ { 0 },
    /*    17 */ { 0 },
    /*    18 */ { 0 },
    /*    19 */ { 0 },
    /*    1a */ { 0 },
    /*    1b */ { 0 },
    /*    1c */ { 0 },
    /*    1d */ { 0 },
    /*    1e */ { 0 },
    /*    1f */ { 0 },
    /*    20 */ { 0 },
    /* !  21 */ { 652, 0, 2, 10, 1, 6, 3 },
    /* "  22 */ { 249, 12, 4, 4, 1, 5, 5 },
    /* #  23 */ { 654, 0, 8, 10, 0, 5, 7 },
    /* $  24 */ { 0, 0, 7, 13, 0, 4, 7 },
    /* %  25 */ { 293, 0, 11, 11, 0, 5, 10 },
    /* &  26 */ { 304, 0, 11, 11, 0, 5, 10 },
    /* '  27 */ { 1023, 0, 1, 4, 1, 5, 2 },
    /* (  28 */ { 315, 0, 4, 11, 0, 6, 3 },
    /* )  29 */ { 319, 0, 4, 11, 0, 6, 3 },
    /* *  2a */ { 210, 12, 5, 5, 0, 6, 5 },
    /* +  2b */ { 93, 13, 7, 7, 1, 8, 8 },
    /* ,  2c */ { 253, 12, 3, 4, 0, 13, 2 },
    /* -  2d */ { 351, 12, 5, 2, 0, 11, 5 },
    /* .  2e */ { 314, 12, 3, 3, 0, 13, 2 },
    /* /  2f */ { 118, 0, 6, 12, 0, 5, 5 },
    /* 0  30 */ { 323, 0, 7, 11, 0, 5, 7 },
    /* 1  31 */ { 662, 0, 4, 10, 1, 5, 7 },
    /* 2  32 */ { 666, 0, 7, 10, 0, 5, 7 },
    /* 3  33 */ { 330, 0, 6, 11, 0, 5, 7 },
    /* 4  34 */ { 840, 0, 7, 9, 0, 6, 7 },
    /* 5  35 */ { 673, 0, 7, 10, 0, 6, 7 },
    /* 6  36 */ { 336, 0, 7, 11, 0, 5, 7 },
    /* 7  37 */ { 847, 0, 7, 9, 0, 6, 7 },
    /* 8  38 */ { 343, 0, 7, 11, 0, 5, 7 },
    /* 9  39 */ { 350, 0, 7, 11, 0, 5, 7 },
    /* :  3a */ { 14, 13, 3, 8, 0, 8, 2 },
    /* ;  3b */ { 854, 0, 3, 9, 0, 8, 2 },
    /* <  3c */ { 100, 13, 7, 7, 1, 8, 8 },
    /* =  3d */ { 256, 12, 7, 4, 1, 9, 8 },
    /* >  3e */ { 107, 13, 7, 7, 1, 8, 8 },
    /* ?  3f */ { 357, 0, 6, 11, 0, 5, 5 },
    /* @  40 */ { 124, 0, 11, 12, 1, 6, 12 },
    /* A  41 */ { 857, 0, 9, 9, 0, 6, 8 },
    /* B  42 */ { 866, 0, 6, 9, 1, 6, 7 },
    /* C  43 */ { 363, 0, 8, 11, 0, 5, 8 },
    /* D  44 */ { 872, 0, 8, 9, 1, 6, 9 },
    /* E  45 */ { 880, 0, 6, 9, 1, 6, 6 },
    /* F  46 */ { 886, 0, 5, 9, 1, 6, 6 },
    /* G  47 */ { 371, 0, 8, 11, 0, 5, 8 },
    /* H  48 */ { 891, 0, 8, 9, 1, 6, 9 },
    /* I  49 */ { 899, 0, 2, 9, 1, 6, 3 },
    /* J  4a */ { 135, 0, 4, 12, 0, 6, 4 },
    /* K  4b */ { 680, 0, 7, 10, 1, 5, 7 },
    /* L  4c */ { 901, 0, 5, 9, 1, 6, 6 },
    /* M  4d */ { 906, 0, 10, 9, 1, 6, 11 },
    /* N  4e */ { 916, 0, 8, 9, 1, 6, 9 },
    /* O  4f */ { 379, 0, 10, 11, 0, 5, 9 },
    /* P  50 */ { 924, 0, 6, 9, 1, 6, 7 },
    /* Q  51 */ { 7, 0, 10, 13, 0, 5, 9 },
    /* R  52 */ { 930, 0, 7, 9, 1, 6, 7 },
    /* S  53 */ { 687, 0, 7, 10, 0, 5, 6 },
    /* T  54 */ { 937, 0, 7, 9, 0, 6, 6 },
    /* U  55 */ { 694, 0, 7, 10, 1, 6, 8 },
    /* V  56 */ { 944, 0, 8, 9, 0, 6, 8 },
    /* W  57 */ { 952, 0, 12, 9, 0, 6, 12 },
    /* X  58 */ { 964, 0, 8, 9, 0, 6, 7 },
    /* Y  59 */ { 972, 0, 8, 9, 0, 6, 7 },
    /* Z  5a */ { 980, 0, 8, 9, 0, 6, 7 },
    /* [  5b */ { 389, 0, 3, 11, 1, 6, 3 },
    /* \  5c */ { 139, 0, 6, 12, -1, 5, 4 },
    /* ]  5d */ { 392, 0, 3, 11, 0, 6, 3 },
    /* ^  5e */ { 192, 12, 7, 6, 1, 5, 8 },
    /* _  5f */ { 118, 12, 6, 1, 0, 16, 5 },
    /* `  60 */ { 317, 12, 4, 3, 0, 5, 3 },
    /* a  61 */ { 17, 13, 7, 8, 0, 8, 6 },
    /* b  62 */ { 395, 0, 7, 11, 1, 5, 7 },
    /* c  63 */ { 24, 13, 6, 8, 0, 8, 6 },
    /* d  64 */ { 402, 0, 8, 11, 0, 5, 7 },
    /* e  65 */ { 30, 13, 7, 8, 0, 8, 6 },
    /* f  66 */ { 701, 0, 5, 10, 0, 5, 4 },
    /* g  67 */ { 706, 0, 7, 10, 0, 8, 7 },
    /* h  68 */ { 713, 0, 6, 10, 1, 5, 7 },
    /* i  69 */ { 719, 0, 3, 10, 0, 5, 3 },
    /* j  6a */ { 17, 0, 4, 13, -1, 5, 3 },
    /* k  6b */ { 722, 0, 6, 10, 1, 5, 6 },
    /* l  6c */ { 728, 0, 2, 10, 1, 5, 3 },
    /* m  6d */ { 114, 13, 10, 7, 1, 8, 11 },
    /* n  6e */ { 124, 12, 6, 7, 1, 8, 7 },
    /* o  6f */ { 37, 13, 7, 8, 0, 8, 7 },
    /* p  70 */ { 730, 0, 7, 10, 1, 8, 7 },
    /* q  71 */ { 737, 0, 7, 10, 0, 8, 7 },
    /* r  72 */ { 130, 12, 4, 7, 1, 8, 4 },
    /* s  73 */ { 44, 13, 5, 8, 0, 8, 5 },
    /* t  74 */ { 744, 0, 5, 10, 0, 6, 4 },
    /* u  75 */ { 49, 13, 7, 8, 0, 8, 7 },
    /* v  76 */ { 134, 12, 7, 7, 0, 8, 6 },
    /* w  77 */ { 141, 12, 10, 7, 0, 8, 9 },
    /* x  78 */ { 151, 12, 6, 7, 0, 8, 5 },
    /* y  79 */ { 749, 0, 7, 10, 0, 8, 6 },
    /* z  7a */ { 157, 12, 6, 7, 0, 8, 5 },
    /* {  7b */ { 410, 0, 4, 11, 0, 6, 3 },
    /* |  7c */ { 21, 0, 2, 13, 1, 5, 3 },
    /* }  7d */ { 414, 0, 4, 11, 0, 6, 3 },
    /* ~  7e */ { 321, 12, 7, 3, 1, 10, 8 },
    /*    7f */ { 0 },
    /* €  80 */ { 418, 0, 7, 11, 0, 5, 7 },
    /*    81 */ { 0 },
    /* ‚  82 */ { 263, 12, 3, 4, 0, 13, 2 },
    /* ƒ  83 */ { 425, 0, 6, 11, 0, 6, 7 },
    /* „  84 */ { 266, 12, 5, 4, 0, 13, 4 },
    /* …  85 */ { 328, 12, 9, 3, 0, 13, 9 },
    /* †  86 */ { 163, 12, 5, 7, 0, 6, 4 },
    /* ‡  87 */ { 988, 0, 5, 9, 0, 6, 4 },
    /* ˆ  88 */ { 337, 12, 5, 3, 0, 5, 4 },
    /* ‰  89 */ { 431, 0, 16, 11, 0, 5, 15 },
    /* Š  8a */ { 145, 0, 7, 12, 0, 3, 6 },
    /* ‹  8b */ { 215, 12, 4, 5, 0, 9, 4 },
    /* Œ  8c */ { 447, 0, 12, 11, 0, 5, 12 },
    /*    8d */ { 0 },
    /* Ž  8e */ { 152, 0, 8, 12, 0, 3, 7 },
    /*    8f */ { 0 },
    /*    90 */ { 0 },
    /* ‘  91 */ { 271, 12, 3, 4, 0, 5, 2 },
    /* ’  92 */ { 274, 12, 3, 4, 0, 5, 2 },
    /* “  93 */ { 277, 12, 5, 4, 0, 5, 4 },
    /* ”  94 */ { 282, 12, 5, 4, 0, 5, 4 },
    /* •  95 */ { 287, 12, 4, 4, 1, 10, 5 },
    /* –  96 */ { 356, 12, 7, 2, 0, 11, 6 },
    /* —  97 */ { 363, 12, 13, 2, 0, 11, 12 },
    /* ˜  98 */ { 342, 12, 5, 3, 0, 5, 4 },
    /* ™  99 */ { 291, 12, 9, 4, 0, 6, 10 },
    /* š  9a */ { 459, 0, 5, 11, 0, 5, 5 },
    /* ›  9b */ { 219, 12, 4, 5, 0, 9, 4 },
    /* œ  9c */ { 56, 13, 12, 8, 0, 8, 12 },
    /*    9d */ { 0 },
    /* ž  9e */ { 756, 0, 6, 10, 0, 5, 5 },
    /* Ÿ  9f */ { 160, 0, 8, 12, 0, 3, 7 },
    /*    a0 */ { 0 },
    /* ¡  a1 */ { 762, 0, 2, 10, 1, 8, 3 },
    /* ¢  a2 */ { 764, 0, 6, 10, 1, 7, 7 },
    /* £  a3 */ { 770, 0, 6, 10, 0, 5, 7 },
    /* ¤  a4 */ { 168, 12, 7, 7, 0, 8, 7 },
    /* ¥  a5 */ { 993, 0, 7, 9, 0, 6, 7 },
    /* ¦  a6 */ { 23, 0, 2, 13, 1, 5, 3 },
    /* §  a7 */ { 464, 0, 5, 11, 0, 5, 5 },
    /* ¨  a8 */ { 376, 12, 5, 2, 0, 6, 5 },
    /* ©  a9 */ { 469, 0, 10, 11, 1, 5, 11 },
    /* ª  aa */ { 300, 12, 5, 4, -1, 3, 3 },
    /* «  ab */ { 223, 12, 7, 5, 0, 9, 6 },
    /* ¬  ac */ { 230, 12, 7, 5, 1, 9, 8 },
    /*    ad */ { 0 },
    /* ®  ae */ { 479, 0, 10, 11, 1, 5, 11 },
    /* ¯  af */ { 381, 12, 6, 2, 0, 6, 5 },
    /* °  b0 */ { 237, 12, 5, 5, 0, 5, 4 },
    /* ±  b1 */ { 68, 13, 7, 8, 1, 7, 8 },
    /* ²  b2 */ { 175, 12, 5, 7, 0, 3, 4 },
    /* ³  b3 */ { 180, 12, 5, 7, 0, 3, 4 },
    /* ´  b4 */ { 347, 12, 4, 3, 0, 5, 3 },
    /* µ  b5 */ { 776, 0, 6, 10, 1, 8, 7 },
    /* ¶  b6 */ { 1000, 0, 6, 9, 0, 6, 5 },
    /* ·  b7 */ { 387, 12, 3, 2, 0, 10, 2 },
    /* ¸  b8 */ { 305, 12, 3, 4, 0, 14, 2 },
    /* ¹  b9 */ { 199, 12, 4, 6, 0, 4, 4 },
    /* º  ba */ { 308, 12, 6, 4, -1, 3, 4 },
    /* »  bb */ { 242, 12, 7, 5, 0, 9, 6 },
    /* ¼  bc */ { 489, 0, 11, 11, 0, 5, 11 },
    /* ½  bd */ { 500, 0, 12, 11, 0, 5, 12 },
    /* ¾  be */ { 512, 0, 12, 11, 0, 5, 12 },
    /* ¿  bf */ { 782, 0, 5, 10, 0, 8, 5 },
    /* À  c0 */ { 168, 0, 9, 12, 0, 3, 8 },
    /* Á  c1 */ { 177, 0, 9, 12, 0, 3, 8 },
    /* Â  c2 */ { 186, 0, 9, 12, 0, 3, 8 },
    /* Ã  c3 */ { 195, 0, 9, 12, 0, 3, 8 },
    /* Ä  c4 */ { 204, 0, 9, 12, 0, 3, 8 },
    /* Å  c5 */ { 213, 0, 9, 12, 0, 3, 8 },
    /* Æ  c6 */ { 1006, 0, 11, 9, 0, 6, 11 },
    /* Ç  c7 */ { 25, 0, 8, 13, 0, 5, 8 },
    /* È  c8 */ { 222, 0, 6, 12, 1, 3, 6 },
    /* É  c9 */ { 228, 0, 6, 12, 1, 3, 6 },
    /* Ê  ca */ { 234, 0, 6, 12, 1, 3, 6 },
    /* Ë  cb */ { 240, 0, 6, 12, 1, 3, 6 },
    /* Ì  cc */ { 246, 0, 4, 12, -1, 3, 3 },
    /* Í  cd */ { 250, 0, 3, 12, 1, 3, 3 },
    /* Î  ce */ { 253, 0, 5, 12, -1, 3, 3 },
    /* Ï  cf */ { 258, 0, 5, 12, -1, 3, 3 },
    /* Ð  d0 */ { 0, 13, 9, 9, 0, 6, 9 },
    /* Ñ  d1 */ { 263, 0, 8, 12, 1, 3, 9 },
    /* Ò  d2 */ { 33, 0, 10, 13, 0, 3, 9 },
    /* Ó  d3 */ { 43, 0, 10, 13, 0, 3, 9 },
    /* Ô  d4 */ { 53, 0, 10, 13, 0, 3, 9 },
    /* Õ  d5 */ { 63, 0, 10, 13, 0, 3, 9 },
    /* Ö  d6 */ { 73, 0, 10, 13, 0, 3, 9 },
    /* ×  d7 */ { 203, 12, 7, 6, 1, 8, 8 },
    /* Ø  d8 */ { 524, 0, 10, 11, 0, 5, 9 },
    /* Ù  d9 */ { 83, 0, 7, 13, 1, 3, 8 },
    /* Ú  da */ { 90, 0, 7, 13, 1, 3, 8 },
    /* Û  db */ { 97, 0, 7, 13, 1, 3, 8 },
    /* Ü  dc */ { 104, 0, 7, 13, 1, 3, 8 },
    /* Ý  dd */ { 271, 0, 8, 12, 0, 3, 7 },
    /* Þ  de */ { 1017, 0, 6, 9, 1, 6, 7 },
    /* ß  df */ { 534, 0, 6, 11, 1, 5, 7 },
    /* à  e0 */ { 540, 0, 7, 11, 0, 5, 6 },
    /* á  e1 */ { 547, 0, 7, 11, 0, 5, 6 },
    /* â  e2 */ { 554, 0, 7, 11, 0, 5, 6 },
    /* ã  e3 */ { 561, 0, 7, 11, 0, 5, 6 },
    /* ä  e4 */ { 787, 0, 7, 10, 0, 6, 6 },
    /* å  e5 */ { 568, 0, 7, 11, 0, 5, 6 },
    /* æ  e6 */ { 75, 13, 11, 8, 0, 8, 10 },
    /* ç  e7 */ { 794, 0, 6, 10, 0, 8, 6 },
    /* è  e8 */ { 575, 0, 7, 11, 0, 5, 6 },
    /* é  e9 */ { 582, 0, 7, 11, 0, 5, 6 },
    /* ê  ea */ { 589, 0, 7, 11, 0, 5, 6 },
    /* ë  eb */ { 800, 0, 7, 10, 0, 6, 6 },
    /* ì  ec */ { 807, 0, 4, 10, -1, 5, 3 },
    /* í  ed */ { 811, 0, 4, 10, 0, 5, 3 },
    /* î  ee */ { 815, 0, 5, 10, -1, 5, 3 },
    /* ï  ef */ { 9, 13, 5, 9, -1, 6, 3 },
    /* ð  f0 */ { 596, 0, 7, 11, 0, 5, 7 },
    /* ñ  f1 */ { 820, 0, 6, 10, 1, 5, 7 },
    /* ò  f2 */ { 603, 0, 7, 11, 0, 5, 7 },
    /* ó  f3 */ { 610, 0, 7, 11, 0, 5, 7 },
    /* ô  f4 */ { 617, 0, 7, 11, 0, 5, 7 },
    /* õ  f5 */ { 624, 0, 7, 11, 0, 5, 7 },
    /* ö  f6 */ { 826, 0, 7, 10, 0, 6, 7 },
    /* ÷  f7 */ { 185, 12, 7, 7, 1, 8, 8 },
    /* ø  f8 */ { 86, 13, 7, 8, 0, 8, 7 },
    /* ù  f9 */ { 631, 0, 7, 11, 0, 5, 7 },
    /* ú  fa */ { 638, 0, 7, 11, 0, 5, 7 },
    /* û  fb */ { 645, 0, 7, 11, 0, 5, 7 },
    /* ü  fc */ { 833, 0, 7, 10, 0, 6, 7 },
    /* ý  fd */ { 111, 0, 7, 13, 0, 5, 6 },
    /* þ  fe */ { 279, 0, 7, 12, 1, 6, 7 },
    /* ÿ  ff */ { 286, 0, 7, 12, 0, 6, 6 }
};

static const Glyph glyphs_icons[] =
{
    /* 00 */ { 0 },                           // EOS
    /* 01 */ { 0 },                           // NORMAL FONT
    /* 02 */ { 0 },                           // SMALL FONT
    /* 03 */ { 0 },
    /* 04 */ { 0 },
    /* 05 */ { 0 },
    /* 06 */ { 0 },                           // ICONS FONT
    /* 07 */ { ATLAS_ICON_CHECKMARK, -2, 2, 20 },
    /* 08 */ { ATLAS_ICON_FULL_SCREEN, -2, 2, 20 },
    /* 09 */ { ATLAS_ICON_FOLDER_OPEN, -2, 2, 20 },
    /* 0a */ { 0 },                           // LF
    /* 0b */ { ATLAS_ICON_WINDOWED, -2, 2, 20 },
    /* 0c */ { ATLAS_ICON_CROSS, -2, 2, 20 },
    /* 0d */ { ATLAS_ICON_RAINBOW, 0, 0, 19 },
    /* 0e */ { ATLAS_ICON_PAUSE, -2, 2, 20 },
    /* 0f */ { ATLAS_ICON_PLAY, -2, 2, 20 },
    /* 10 */ { ATLAS_ICON_PREVIOUS_FRAME, -2, 2, 20 },
    /* 11 */ { ATLAS_ICON_RESIZE_CORNER, 0, 0, 11 },
    /* 12 */ { ATLAS_ICON_MOUSE_CURSOR_RESIZE, -8, -8, 0 },
    /* 13 */ { ATLAS_ICON_GIGA_OFF, -2, 2, 20 },
    /* 14 */ { ATLAS_ICON_MOUSE_CURSOR_POINTER, -2, -2, 0 },
    /* 15 */ { ATLAS_ICON_SELECT_MODEL_RESET, -2, 2, 20 },
    /* 16 */ { ATLAS_ICON_GIGA_LOW, -2, 2, 20 },
    /* 17 */ { ATLAS_ICON_GIGA_HIGH, -2, 2, 20 },
    /* 18 */ { ATLAS_ICON_TAPE, -2, 2, 20 },
    /* 19 */ { ATLAS_ICON_FLOPPY, -2, 2, 20 },
    /* 1a */ { ATLAS_ICON_PIN_OFF, -2, 2, 20 },
    /* 1b */ { ATLAS_ICON_PIN_ON, -2, 2, 20 },
    /* 1c */ { ATLAS_ICON_DISPLAY, -2, 2, 20 },
    /* 1d */ { ATLAS_ICON_VERTICAL_MARK, 0, 2, 3 },
    /* 1e */ { ATLAS_ICON_HORIZONTAL_MARK, 0, 0, 16 },
    /* 1f */ { ATLAS_ICON_NEXT_FRAME, -2, 2, 20 },
    /* 20 */ { 0 },                           // SPACE
    /* 21 */ { ATLAS_ICON_STOP, -2, 2, 20 },
    /* 22 */ { ATLAS_ICON_REWIND, -2, 2, 20 },
    /* 23 */ { ATLAS_ICON_HARD_DISK, -2, 2, 20 },
    /* 24 */ { ATLAS_ICON_USB_STICK, -2, 2, 20 },
    /* 25 */ { ATLAS_ICON_MEMORY, -2, 2, 20 },
    /* 26 */ { ATLAS_ICON_CD_DVD, -2, 2, 20 },
    /* 27 */ { ATLAS_ICON_LINK, -2, 2, 20 },
    /* 28 */ { ATLAS_ICON_CLOSED_FOLDER, -2, 2, 20 },
    /* 29 */ { ATLAS_ICON_EJECT, -2, 2, 20 },
    /* 2a */ { ATLAS_ICON_ENTER_UP, -2, 2, 20 },
    /* 2b */ { ATLAS_ICON_REFRESH, -2, 2, 20 },
    /* 2c */ { ATLAS_ICON_UI_DETACH, -2, 2, 20 },
    /* 2d */ { ATLAS_ICON_UI_ATTACH, -2, 2, 20 },
    /* 2e */ { ATLAS_ICON_MOUSE_CURSOR_TEXT, -2, -2, 20 },
    /* 2f */ { ATLAS_ICON_JOYSTICK, -2, 2, 20 },
    /* 30 */ { ATLAS_ICON_LARGE_RIGHT_ARROW, -2, 2, 20 },
    /* 31 */ { ATLAS_ICON_FLASH, -2, 2, 20 },
    /* 32 */ { ATLAS_ICON_FLOPPY_3_INCH, -2, 2, 20 },
    /* 33 */ { ATLAS_ICON_WARNING, -2, 2, 20 },
    /* 34 */ { ATLAS_ICON_SPEAKER, -2, 2, 20 },
    /* 35 */ { ATLAS_ICON_FOLDER_ZIP, -2, 2, 20 },
    /* 36 */ { ATLAS_ICON_KEYBOARD, -2, 2, 20 },
    /* 37 */ { ATLAS_ICON_UP_ARROW, 0, 2, 20 },
    /* 38 */ { ATLAS_ICON_DOWN_ARROW, 0, 2, 20 },
    /* 39 */ { ATLAS_ICON_RECORD, -2, 2, 20 },
    /* 3a */ { ATLAS_ICON_BOOKMARK, -2, 2, 20 },
    /* 3b */ { ATLAS_ICON_NEW, -2, 2, 20 },
    /* 3c */ { ATLAS_ICON_SAVE, -2, 2, 20 },
    /* 3d */ { ATLAS_ICON_SETTINGS, -2, 2, 20 },
    /* 3e */ { ATLAS_ICON_PULSE, -2, 2, 20 },
    /* 3f */ { ATLAS_ICON_FORWARD, -2, 2, 20 },
    /* 40 */ { ATLAS_ICON_UNDO, -2, 2, 20 },
    /* 41 */ { ATLAS_ICON_SEARCH, -2, 2, 20 },
    /* 42 */ { ATLAS_ICON_EDIT, -2, 2, 20 },
    /* 43 */ { ATLAS_ICON_ARROW_STEP_IN, -2, 2, 20 },
    /* 44 */ { ATLAS_ICON_ARROW_STEP_OVER, -2, 2, 20 },
    /* 45 */ { ATLAS_ICON_ARROW_STEP_OUT, -2, 2, 20 },
    /* 46 */ { ATLAS_ICON_ADD, -2, 2, 20 },
    /* 47 */ { ATLAS_ICON_MY_LOCATION, -2, 2, 20 },
    /* 48 */ { ATLAS_ICON_ARROW_STEP_BACK, -2, 2, 20 },
    /* 49 */ { 0 },
    /* 4a */ { 0 },
    /* 4b */ { 0 },
    /* 4c */ { 0 },
    /* 4d */ { 0 },
    /* 4e */ { 0 },
    /* 4f */ { 0 },
    /* 50 */ { 0 },
    /* 51 */ { 0 },
    /* 52 */ { 0 },
    /* 53 */ { 0 },
    /* 54 */ { 0 },
    /* 55 */ { 0 },
    /* 56 */ { 0 },
    /* 57 */ { 0 },
    /* 58 */ { 0 },
    /* 59 */ { 0 },
    /* 5a */ { 0 },
    /* 5b */ { 0 },
    /* 5c */ { 0 },
    /* 5d */ { 0 },
    /* 5e */ { 0 },
    /* 5f */ { 0 },
    /* 60 */ { 0 },
    /* 61 */ { 0 },
    /* 62 */ { 0 },
    /* 63 */ { 0 },
    /* 64 */ { 0 },
    /* 65 */ { 0 },
    /* 66 */ { 0 },
    /* 67 */ { 0 },
    /* 68 */ { 0 },
    /* 69 */ { 0 },
    /* 6a */ { 0 },
    /* 6b */ { 0 },
    /* 6c */ { 0 },
    /* 6d */ { 0 },
    /* 6e */ { 0 },
    /* 6f */ { 0 },
    /* 70 */ { 0 },
    /* 71 */ { 0 },
    /* 72 */ { 0 },
    /* 73 */ { 0 },
    /* 74 */ { 0 },
    /* 75 */ { 0 },
    /* 76 */ { 0 },
    /* 77 */ { 0 },
    /* 78 */ { 0 },
    /* 79 */ { 0 },
    /* 7a */ { 0 },
    /* 7b */ { 0 },
    /* 7c */ { 0 },
    /* 7d */ { 0 },
    /* 7e */ { 0 },
    /* 7f */ { 0 },
    /* 80 */ { 0 },
    /* 81 */ { 0 },
    /* 82 */ { 0 },
    /* 83 */ { 0 },
    /* 84 */ { 0 },
    /* 85 */ { 0 },
    /* 86 */ { 0 },
    /* 87 */ { 0 },
    /* 88 */ { 0 },
    /* 89 */ { 0 },
    /* 8a */ { 0 },
    /* 8b */ { 0 },
    /* 8c */ { 0 },
    /* 8d */ { 0 },
    /* 8e */ { 0 },
    /* 8f */ { 0 },
    /* 90 */ { 0 },
    /* 91 */ { 0 },
    /* 92 */ { 0 },
    /* 93 */ { 0 },
    /* 94 */ { 0 },
    /* 95 */ { 0 },
    /* 96 */ { 0 },
    /* 97 */ { 0 },
    /* 98 */ { 0 },
    /* 99 */ { 0 },
    /* 9a */ { 0 },
    /* 9b */ { 0 },
    /* 9c */ { 0 },
    /* 9d */ { 0 },
    /* 9e */ { 0 },
    /* 9f */ { 0 },
    /* a0 */ { 0 },
    /* a1 */ { 0 },
    /* a2 */ { 0 },
    /* a3 */ { 0 },
    /* a4 */ { 0 },
    /* a5 */ { 0 },
    /* a6 */ { 0 },
    /* a7 */ { 0 },
    /* a8 */ { 0 },
    /* a9 */ { 0 },
    /* aa */ { 0 },
    /* ab */ { 0 },
    /* ac */ { 0 },
    /* ad */ { 0 },
    /* ae */ { 0 },
    /* af */ { 0 },
    /* b0 */ { 0 },
    /* b1 */ { 0 },
    /* b2 */ { 0 },
    /* b3 */ { 0 },
    /* b4 */ { 0 },
    /* b5 */ { 0 },
    /* b6 */ { 0 },
    /* b7 */ { 0 },
    /* b8 */ { 0 },
    /* b9 */ { 0 },
    /* ba */ { 0 },
    /* bb */ { 0 },
    /* bc */ { 0 },
    /* bd */ { 0 },
    /* be */ { 0 },
    /* bf */ { 0 },
    /* c0 */ { 0 },
    /* c1 */ { 0 },
    /* c2 */ { 0 },
    /* c3 */ { 0 },
    /* c4 */ { 0 },
    /* c5 */ { 0 },
    /* c6 */ { 0 },
    /* c7 */ { 0 },
    /* c8 */ { 0 },
    /* c9 */ { 0 },
    /* ca */ { 0 },
    /* cb */ { 0 },
    /* cc */ { 0 },
    /* cd */ { 0 },
    /* ce */ { 0 },
    /* cf */ { 0 },
    /* d0 */ { 0 },
    /* d1 */ { 0 },
    /* d2 */ { 0 },
    /* d3 */ { 0 },
    /* d4 */ { 0 },
    /* d5 */ { 0 },
    /* d6 */ { 0 },
    /* d7 */ { 0 },
    /* d8 */ { 0 },
    /* d9 */ { 0 },
    /* da */ { 0 },
    /* db */ { 0 },
    /* dc */ { 0 },
    /* dd */ { 0 },
    /* de */ { 0 },
    /* df */ { 0 },
    /* e0 */ { 0 },
    /* e1 */ { 0 },
    /* e2 */ { 0 },
    /* e3 */ { 0 },
    /* e4 */ { 0 },
    /* e5 */ { 0 },
    /* e6 */ { 0 },
    /* e7 */ { 0 },
    /* e8 */ { 0 },
    /* e9 */ { 0 },
    /* ea */ { 0 },
    /* eb */ { 0 },
    /* ec */ { 0 },
    /* ed */ { 0 },
    /* ee */ { 0 },
    /* ef */ { 0 },
    /* f0 */ { 0 },
    /* f1 */ { 0 },
    /* f2 */ { 0 },
    /* f3 */ { 0 },
    /* f4 */ { 0 },
    /* f5 */ { 0 },
    /* f6 */ { 0 },
    /* f7 */ { 0 },
    /* f8 */ { 0 },
    /* f9 */ { 0 },
    /* fa */ { 0 },
    /* fb */ { 0 },
    /* fc */ { 0 },
    /* fd */ { 0 },
    /* fe */ { 0 },
    /* ff */ { 0 }
};

static Glyph glyphs_mono[256]; // From the table of the atlas builder

static const Glyph* const glyphs[FONT_COUNT] =
{
    glyphs_large,
    glyphs_small,
    glyphs_mono,
    glyphs_icons
};

// The position of each font in the atlas, added to the one of its glyphs. The fixed width font and the icons have the position of each one
static const struct { float x, y; } font_origins[FONT_COUNT] =
{
    { ATLAS_FONT_NORMAL_X, ATLAS_FONT_NORMAL_Y },
    { ATLAS_FONT_SMALL_X, ATLAS_FONT_SMALL_Y },
    { 0, 0 },
    { 0, 0 }
};

static const Kerning kernings_large[] =
{
    // Selawik has no kerning, and C doesn't allow an empty array
    { 0, 0, 0 }
};

static const Kerning kernings_small[] =
{
    // Selawik has no kerning, and C doesn't allow an empty array
    { 0, 0, 0 }
};

static const Kerning* const kernings[TEXT_FONT_COUNT] =
{
    kernings_large,
    kernings_small,
    NULL
};

static const int kerning_counts[TEXT_FONT_COUNT] =
{
    (int)(sizeof(kernings_large) / sizeof(kernings_large[0])),
    (int)(sizeof(kernings_small) / sizeof(kernings_small[0])),
    0
};

static void build_kerning_table(void)
{
    for (int i = 0; i < TEXT_FONT_COUNT; i++)
    {
        for (int j = 0; j < kerning_counts[i]; j++)
        {
            kerning_table[i][kernings[i][j].first][kernings[i][j].second] = kernings[i][j].amount;
        }
    }
}

// Changes the current font if the character is a font code
static bool select_font(uint8_t c)
{
    if (c == UI_TEXT_FONT_NORMAL[0])
    {
        current_font = FONT_NORMAL;
        return true;
    }

    if (c == UI_TEXT_FONT_SMALL[0])
    {
        current_font = FONT_SMALL;
        return true;
    }

    if (c == UI_TEXT_FONT_MONO[0])
    {
        current_font = FONT_MONO;
        return true;
    }

    if (c == UI_TEXT_FONT_ICONS[0])
    {
        current_font = FONT_ICONS;
        return true;
    }

    return false;
}

uint8_t* UI_text_load_image(int resource_id, int* width, int* height)
{
    size_t size;
    const uint8_t* resource_bytes = File_get_resource(resource_id, "PNG", &size);

    int channels;
    return resource_bytes != NULL ? stbi_load_from_memory(resource_bytes, (int)size, width, height, &channels, 4) : NULL;
}

uint8_t* UI_text_decode_image(const uint8_t* data, size_t length, int* width, int* height)
{
    int channels;
    if (!stbi_info_from_memory(data, (int)length, width, height, &channels) || *width < 1 || *height < 1 || *width > IMAGE_SIZE_MAX || *height > IMAGE_SIZE_MAX)
    {
        return NULL;
    }
    return stbi_load_from_memory(data, (int)length, width, height, &channels, 4);
}

static GLuint load_texture(int resource_id, GLint filter, float* width, float* height)
{
    int image_width = 0;
    int image_height = 0;
    uint8_t* image = UI_text_load_image(resource_id, &image_width, &image_height);

    const GLuint id = Texture_create(filter, filter);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image_width, image_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, image);

    stbi_image_free(image);

    *width = (float)image_width;
    *height = (float)image_height;
    return id;
}

// The icons and the keyboard have the same texture coordinates in both textures
static void load_texture_2x(void)
{
    float width;
    float height;
    texture_2x = load_texture(IDR_TEXTURE_2X, GL_LINEAR, &width, &height);

    for (int i = 0; i < TEXT_FONT_COUNT; i++)
    {
        for (int j = 0; j < 256; j++)
        {
            const Texture_Glyph* g = &texture_glyphs_2x[i][j];
            glyph_uv_2x[i][j] = (GlyphUV){ g->x / width, g->y / height, (g->x + g->width) / width, (g->y + g->height) / height };
        }
    }
}

static void begin_render(const float rgba[4])
{
    glUseProgram(shader_id);

    ui_uniform_set_resolution(u_screen_size, cached_resolution, UI_viewport_width, UI_viewport_height);
    ui_uniform_set_color(u_text_rgba, cached_text_rgba, rgba);

    glActiveTexture(GL_TEXTURE0);
    if (UI_scale != 1.0f && texture_2x == 0)
    {
        load_texture_2x();
    }
    glBindTexture(GL_TEXTURE_2D, UI_scale != 1.0f ? texture_2x : texture);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
}

static void flush_glyphs(size_t glyph_count)
{
    const GLsizei vertex_count = (GLsizei)(glyph_count * VERTS_PER_GLYPH);

    if (ring_head + vertex_count > RING_VERTS)
    {
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)RING_VERTS * sizeof(GlyphVertex), NULL, GL_STREAM_DRAW);
        ring_head = 0;
    }

    glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)ring_head * sizeof(GlyphVertex), (GLsizeiptr)vertex_count * sizeof(GlyphVertex), scratch);
    glDrawArrays(GL_TRIANGLES, ring_head, vertex_count);
    ring_head += vertex_count;
}

static void build_mono_glyphs(void)
{
    for (int i = 0; i < 256; i++)
    {
        const Texture_Glyph* g = &texture_glyphs_mono[i];
        if (g->width > 0)
        {
            glyphs_mono[i] = (Glyph){ g->x, g->y, g->width, g->height, g->x_offset, MONO_BASELINE + g->y_offset, MONO_ADVANCE };
        }
    }
}

void UI_text_init(void)
{
    build_mono_glyphs();

    texture = load_texture(IDR_TEXTURE, GL_NEAREST, &texture_width, &texture_height);

    for (int i = 0; i < FONT_COUNT; i++)
    {
        for (int j = 0; j < 256; j++)
        {
            if (glyphs[i][j].width == 0)
            {
                continue;
            }
            glyph_uv[i][j].s0 = (font_origins[i].x + glyphs[i][j].x) / texture_width;
            glyph_uv[i][j].s1 = glyph_uv[i][j].s0 + glyphs[i][j].width / texture_width;
            glyph_uv[i][j].t0 = (font_origins[i].y + glyphs[i][j].y) / texture_height;
            glyph_uv[i][j].t1 = glyph_uv[i][j].t0 + glyphs[i][j].height / texture_height;
        }
    }

    shader_id = Shader_compile(IDR_SHADER_TEXT_VERT, IDR_SHADER_TEXT_FRAG);

    glUseProgram(shader_id);
    u_screen_size = glGetUniformLocation(shader_id, "u_screen_size");
    u_text_rgba = glGetUniformLocation(shader_id, "u_text_rgba");
    glUniform1i(glGetUniformLocation(shader_id, "u_atlas"), 0);

    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)RING_VERTS * sizeof(GlyphVertex), NULL, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(GlyphVertex), (void*)offsetof(GlyphVertex, x));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(GlyphVertex), (void*)offsetof(GlyphVertex, s));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    ring_head = 0;

    build_kerning_table();
}

void UI_text_clean_up(void)
{
    glDeleteProgram(shader_id);
    glDeleteBuffers(1, &VBO);
    glDeleteVertexArrays(1, &VAO);
    glDeleteTextures(1, &texture);
    glDeleteTextures(1, &texture_2x);
}

void UI_text_render(const char* text, float x, float y, const float rgba[4])
{
    UI_text_render_trim(text, x, y, rgba, 0.0f);
}

void UI_text_render_mono(const char* text, float x, float y, const float rgba[4])
{
    char line[MONO_TEXT_SIZE];
    snprintf(line, sizeof(line), UI_TEXT_FONT_MONO "%s", text);
    UI_text_render(line, x, y, rgba);
}

void UI_text_render_trim(const char* text, float x, float y, const float rgba[4], float text_trim_width)
{
    if (text == NULL || *text == '\0')
    {
        return;
    }

    bool dim_color = false;
    bool change_dim = false;
    size_t glyph_count = 0;
    GlyphVertex* v = scratch;

    // Text that fits isn't trimmed, so its last glyphs don't need room for the ellipsis
    if (text_trim_width > 0.0f && UI_text_width(text) <= text_trim_width)
    {
        text_trim_width = 0.0f;
    }

    uint8_t prev_c = 0;
    uint8_t c = 0;
    bool trimmed = false;
    const float start_x = x;
    // The end of the last glyph, before the spaces that follow it
    float glyphs_end_x = x;
    for (const char* p = text; !trimmed; prev_c = c)
    {
        p += Code_page_read_character(p, &c);
        if (c == 0)
        {
            break;
        }

        if (c == '\n')
        {
            x = start_x;
            glyphs_end_x = x;
            y += font_line_height[current_font];
            continue;
        }

        if (select_font(c))
        {
            continue;
        }

        if (c == UI_TEXT_DIM[0])
        {
            change_dim = true;
        }

        if (c == ' ')
        {
            x += font_space_width[current_font];
            continue;
        }

        if (!change_dim)
        {
            const Glyph* g = &glyphs[current_font][c];
            if (g->width == 0)
            {
                continue;
            }

            // The glyph is drawn if there is still room for the ellipsis after it, otherwise the ellipsis follows the last glyph
            const float ellipsis_advance = glyphs[current_font][0x85].x_advance;
            if (text_trim_width > 0.0f && x + (current_font < TEXT_FONT_COUNT ? kerning_table[current_font][prev_c][c] : 0.0f) + g->x_advance + ellipsis_advance - start_x > text_trim_width)
            {
                c = 0x85;
                g = &glyphs[current_font][c];
                x = glyphs_end_x;
                trimmed = true;
            }

            if (current_font < TEXT_FONT_COUNT)
            {
                x += kerning_table[current_font][prev_c][c];
            }

            float x0;
            float y0;
            float width = g->width;
            float height = g->height;
            const GlyphUV* uv = &glyph_uv[current_font][c];

            if (UI_scale != 1.0f && current_font < TEXT_FONT_COUNT)
            {
                // Only the baseline goes to a whole pixel: rounding the x of each glyph would make uneven gaps between them
                const Texture_Glyph* g_2x = &texture_glyphs_2x[current_font][c];
                x0 = x + g_2x->x_offset / TEXTURE_2X_PIXELS;
                y0 = UI_to_pixels(y + font_baseline[current_font]) / UI_scale + g_2x->y_offset / TEXTURE_2X_PIXELS;
                width = g_2x->width / TEXTURE_2X_PIXELS;
                height = g_2x->height / TEXTURE_2X_PIXELS;
                uv = &glyph_uv_2x[current_font][c];
            }
            else
            {
                x0 = UI_to_pixels(x + g->x_offset) / UI_scale;
                y0 = UI_to_pixels(y + g->y_offset + (current_font == FONT_SMALL ? 2.0f : 0.0f)) / UI_scale;
            }

            const float x1 = x0 + width;
            const float y1 = y0 + height;

            v[0] = (GlyphVertex){ x0, y0, uv->s0, uv->t0 };
            v[1] = (GlyphVertex){ x1, y0, uv->s1, uv->t0 };
            v[2] = (GlyphVertex){ x1, y1, uv->s1, uv->t1 };
            v[3] = (GlyphVertex){ x0, y0, uv->s0, uv->t0 };
            v[4] = (GlyphVertex){ x1, y1, uv->s1, uv->t1 };
            v[5] = (GlyphVertex){ x0, y1, uv->s0, uv->t1 };
            v += VERTS_PER_GLYPH;

            x += g->x_advance;
            glyphs_end_x = x;

            glyph_count++;
        }

        if (change_dim || glyph_count == SCRATCH_GLYPHS)
        {
            begin_render(dim_color ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : rgba);
            flush_glyphs(glyph_count);
            glyph_count = 0;
            v = scratch;
            if (change_dim)
            {
                change_dim = false;
                dim_color = !dim_color;
            }
        }
    }

    if (glyph_count > 0)
    {
        begin_render(dim_color ? UI_theme_current->CONTROLS_DIM_TEXT_COLOR : rgba);
        flush_glyphs(glyph_count);
    }

    current_font = FONT_NORMAL;
}

void UI_text_render_image(float src_x, float src_y, float width, float height, float x, float y, const float rgba[4])
{
    const float s0 = src_x / texture_width;
    const float s1 = (src_x + width) / texture_width;
    const float t0 = src_y / texture_height;
    const float t1 = (src_y + height) / texture_height;
    x = UI_to_pixels(x) / UI_scale;
    y = UI_to_pixels(y) / UI_scale;
    const float x1 = x + width;
    const float y1 = y + height;

    scratch[0] = (GlyphVertex){ x, y, s0, t0 };
    scratch[1] = (GlyphVertex){ x1, y, s1, t0 };
    scratch[2] = (GlyphVertex){ x1, y1, s1, t1 };
    scratch[3] = (GlyphVertex){ x, y, s0, t0 };
    scratch[4] = (GlyphVertex){ x1, y1, s1, t1 };
    scratch[5] = (GlyphVertex){ x, y1, s0, t1 };

    begin_render(rgba);
    flush_glyphs(1);
}

void UI_text_render_texture(unsigned int texture_id, float x, float y, float width, float height, const float rgba[4])
{
    const float x1 = UI_to_pixels(x + width) / UI_scale;
    const float y1 = UI_to_pixels(y + height) / UI_scale;
    x = UI_to_pixels(x) / UI_scale;
    y = UI_to_pixels(y) / UI_scale;

    scratch[0] = (GlyphVertex){ x, y, 0.0f, 0.0f };
    scratch[1] = (GlyphVertex){ x1, y, 1.0f, 0.0f };
    scratch[2] = (GlyphVertex){ x1, y1, 1.0f, 1.0f };
    scratch[3] = (GlyphVertex){ x, y, 0.0f, 0.0f };
    scratch[4] = (GlyphVertex){ x1, y1, 1.0f, 1.0f };
    scratch[5] = (GlyphVertex){ x, y1, 0.0f, 1.0f };

    begin_render(rgba);
    glBindTexture(GL_TEXTURE_2D, texture_id);
    flush_glyphs(1);
}

float UI_text_line_height(void)
{
    return font_line_height[current_font];
}

float UI_text_width(const char* text)
{
    return (float)UI_text_width_count(text, (uint16_t)-1, (uint16_t)-1);
}

float UI_text_height(const char* text)
{
    return UI_text_line_height() * (string_count_char_occurrences(text, '\n') + ((text[strlen(text) - 1] == '\n' ? 0 : 1)));
}

uint16_t UI_text_width_count(const char* text, uint16_t count, uint16_t length)
{
    if (text == NULL || *text == '\0')
    {
        return 0;
    }

    const Font previous_font = current_font;

    int max_length = 0;
    int text_length = 0;
    uint8_t prev_c = 0;
    uint8_t c = 0;
    const char* p = text;
    for (; *p != '\0' && p - text < count; prev_c = c)
    {
        if (text_length >= length)
        {
            break;
        }

        p += Code_page_read_character(p, &c);

        if (c == '\n')
        {
            if (text_length > max_length)
            {
                max_length = text_length;
            }
            text_length = 0;
            continue;
        }

        if (select_font(c))
        {
            continue;
        }

        if (c == ' ')
        {
            text_length += (int)font_space_width[current_font];
            continue;
        }

        if (glyphs[current_font][c].width == 0)
        {
            continue;
        }

        if (current_font < TEXT_FONT_COUNT)
        {
            text_length += kerning_table[current_font][prev_c][c];
        }
        text_length += (int)glyphs[current_font][c].x_advance;
    }

    current_font = previous_font;

    return (uint16_t)(length == (uint16_t)-1 ? (text_length > max_length ? text_length : max_length) : p - text);
}

bool UI_text_is_valid_char(uint32_t c)
{
    return (c < 0x7f || c >= 0xa0) && glyphs_large[(uint8_t)Code_page_unicode_to_cp1252(c)].x_advance != 0.0f;
}

void UI_text_set_font(const char* font)
{
    select_font((uint8_t)font[0]);
}
