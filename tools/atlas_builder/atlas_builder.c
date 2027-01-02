// Atlas builder: puts the pictures of src/resources/images/atlas together in texture.png and writes their coordinates in texture_atlas.h.
// It also makes texture_2x.png, the same atlas with the pictures of images/atlas_2x and the fonts drawn at double size, and texture_fonts_2x.h.
// The fonts come from the .ttf files of resources/fonts. The fixed width one is drawn in both textures.
// See README.md in this folder.

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "miniz.h"
#include "stb_image.h"

#pragma warning(push, 3)
#pragma warning(disable: 4505) // Functions of the library that aren't used
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#pragma warning(pop)

#define ATLAS_WIDTH     1024
#define ATLAS_HEIGHT    1024
#define PICTURE_GAP     1    // Transparent pixels between two pictures
#define PICTURES_MAX    512
#define NAME_LENGTH_MAX 64
#define BYTES_PER_PIXEL 4
#define PNG_LEVEL       10   // The best compression of miniz
#define ATLAS_2X_WIDTH  (ATLAS_WIDTH * 2)
#define ATLAS_2X_HEIGHT (ATLAS_HEIGHT * 2)
#define FONT_COUNT      3
#define FONT_MONO       2    // Its index
#define CODE_PAGE       1252 // The one of the texts of BadZX
#define CHARACTER_COUNT 256
#define ORDINAL_SIZE    0.62f // Of the letters of the ordinals, relative to the font
#define ORDINAL_RAISE   0.4f // In ems
#define GLYPH_FLATNESS  0.35f // The error of the curves in pixels, the one that stb_truetype uses

typedef struct
{
    char name[NAME_LENGTH_MAX]; // In upper case, as in the header
    bool is_icon;
    uint8_t* pixels;
    uint8_t* pixels_2x;         // Without a picture at double size, NULL
    int width;
    int height;
    int x;
    int y;
} Picture;

typedef struct
{
    int y;
    int height;
    int used_width;
} Row;

typedef struct
{
    const char* picture_name;   // The one of its picture at 100 %, in upper case. The fixed width one has no picture
    const char* file_name;
    float size;                 // Pixels per em at 100 %
} Font;

typedef struct
{
    int x;
    int y;
    int width;
    int height;
    int x_offset;               // From the position of the text
    int y_offset;               // From the baseline
} Glyph;

static const Font fonts[FONT_COUNT] =
{
    { "FONT_NORMAL", "selawk.ttf", 16.0f },
    { "FONT_SMALL", "selawk.ttf", 13.0f },
    { "FONT_MONO", "CascadiaMono-Regular.ttf", 13.6533f } // 8 pixels per character
};

static Glyph glyphs[FONT_COUNT][CHARACTER_COUNT];
static Glyph glyphs_mono[CHARACTER_COUNT]; // At 100 %
static Picture pictures[PICTURES_MAX];
static int picture_count = 0;
static Row rows[PICTURES_MAX];
static int row_count = 0;
static uint8_t atlas[ATLAS_WIDTH * ATLAS_HEIGHT * BYTES_PER_PIXEL];
static uint8_t atlas_2x[ATLAS_2X_WIDTH * ATLAS_2X_HEIGHT * BYTES_PER_PIXEL];

// The name of a picture is its file name without ".png", in upper case. It must be valid in a #define
static bool set_picture_name(Picture* picture, const char* file_name)
{
    const size_t length = strlen(file_name) - strlen(".png");
    if (length == 0 || length >= NAME_LENGTH_MAX)
    {
        return false;
    }

    for (size_t i = 0; i < length; i++)
    {
        const char c = file_name[i];
        if (c >= 'a' && c <= 'z')
        {
            picture->name[i] = (char)(c - 'a' + 'A');
        }
        else if ((c >= '0' && c <= '9') || c == '_')
        {
            picture->name[i] = c;
        }
        else
        {
            return false;
        }
    }

    picture->name[length] = '\0';
    return true;
}

// The picture at double size has the same name in another folder, and may not exist
static bool load_picture_2x(Picture* picture, const char* folder_2x, const char* file_name)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\%s", folder_2x, file_name);
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
    {
        return true;
    }

    int width;
    int height;
    int channels;
    picture->pixels_2x = stbi_load(path, &width, &height, &channels, BYTES_PER_PIXEL);
    if (picture->pixels_2x == NULL)
    {
        printf("%s can't be read: %s\n", path, stbi_failure_reason());
        return false;
    }

    if (width != picture->width * 2 || height != picture->height * 2)
    {
        printf("%s must be %d x %d\n", path, picture->width * 2, picture->height * 2);
        return false;
    }

    return true;
}

static bool load_folder(const char* folder, const char* folder_2x, bool is_icon)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\*.png", folder);

    WIN32_FIND_DATAA found;
    const HANDLE find = FindFirstFileA(path, &found);
    if (find == INVALID_HANDLE_VALUE)
    {
        printf("There are no .png files in %s\n", folder);
        return false;
    }

    bool result = true;
    do
    {
        if (picture_count == PICTURES_MAX)
        {
            printf("Too many pictures, the maximum is %d\n", PICTURES_MAX);
            result = false;
            break;
        }

        Picture* picture = &pictures[picture_count];
        picture->is_icon = is_icon;
        if (!set_picture_name(picture, found.cFileName))
        {
            printf("%s: the name can only have lowercase letters, digits and _\n", found.cFileName);
            result = false;
            break;
        }

        snprintf(path, sizeof(path), "%s\\%s", folder, found.cFileName);
        int channels;
        picture->pixels = stbi_load(path, &picture->width, &picture->height, &channels, BYTES_PER_PIXEL);
        if (picture->pixels == NULL)
        {
            printf("%s can't be read: %s\n", path, stbi_failure_reason());
            result = false;
            break;
        }

        if (!load_picture_2x(picture, folder_2x, found.cFileName))
        {
            result = false;
            break;
        }

        picture_count++;
    }
    while (FindNextFileA(find, &found));

    FindClose(find);
    return result;
}

// The tallest first, so the rows waste little space, then by name, so the result doesn't depend on the order of the files
static int compare_heights(const void* a, const void* b)
{
    const Picture* picture_a = a;
    const Picture* picture_b = b;

    if (picture_a->height != picture_b->height)
    {
        return picture_b->height - picture_a->height;
    }

    const int names = strcmp(picture_a->name, picture_b->name);
    return names != 0 ? names : picture_a->is_icon - picture_b->is_icon;
}

static int compare_names(const void* a, const void* b)
{
    const Picture* picture_a = a;
    const Picture* picture_b = b;

    return picture_a->is_icon != picture_b->is_icon ? picture_a->is_icon - picture_b->is_icon : strcmp(picture_a->name, picture_b->name);
}

// Puts each picture in the first row with room for it, or in a new one
static bool place_pictures(void)
{
    qsort(pictures, picture_count, sizeof(Picture), compare_heights);

    int next_row_y = 0;
    for (int i = 0; i < picture_count; i++)
    {
        Picture* picture = &pictures[i];

        int row = 0;
        while (row < row_count && rows[row].used_width + picture->width > ATLAS_WIDTH)
        {
            row++;
        }

        if (row == row_count)
        {
            if (picture->width > ATLAS_WIDTH || next_row_y + picture->height > ATLAS_HEIGHT)
            {
                printf("%s doesn't fit in the atlas (%d x %d)\n", picture->name, ATLAS_WIDTH, ATLAS_HEIGHT);
                return false;
            }

            rows[row_count++] = (Row){ next_row_y, picture->height, 0 };
            next_row_y += picture->height + PICTURE_GAP;
        }

        picture->x = rows[row].used_width;
        picture->y = rows[row].y;
        rows[row].used_width += picture->width + PICTURE_GAP;
    }

    return true;
}

static void copy_pixels(uint8_t* target, int target_width, int x, int y, const uint8_t* pixels, int width, int height)
{
    const size_t line_size = (size_t)width * BYTES_PER_PIXEL;
    for (int i = 0; i < height; i++)
    {
        memcpy(&target[((y + i) * target_width + x) * BYTES_PER_PIXEL], &pixels[i * line_size], line_size);
    }
}

static void draw_pictures(void)
{
    for (int i = 0; i < picture_count; i++)
    {
        const Picture* picture = &pictures[i];
        copy_pixels(atlas, ATLAS_WIDTH, picture->x, picture->y, picture->pixels, picture->width, picture->height);
    }
}

static bool is_font(const Picture* picture)
{
    for (int i = 0; i < FONT_COUNT; i++)
    {
        if (strcmp(picture->name, fonts[i].picture_name) == 0)
        {
            return true;
        }
    }

    return false;
}

// Draws a picture at double size, as OpenGL enlarges it with GL_LINEAR
static void draw_enlarged_picture(const Picture* picture)
{
    for (int y = 0; y < picture->height * 2; y++)
    {
        // The nearest pixel weighs 3 / 4, and the next one on the same side 1 / 4
        const int y_near = y / 2;
        const int y_far = min(max(y_near + (y % 2 == 0 ? -1 : 1), 0), picture->height - 1);

        for (int x = 0; x < picture->width * 2; x++)
        {
            const int x_near = x / 2;
            const int x_far = min(max(x_near + (x % 2 == 0 ? -1 : 1), 0), picture->width - 1);

            const uint8_t* near_line = &picture->pixels[y_near * picture->width * BYTES_PER_PIXEL];
            const uint8_t* far_line = &picture->pixels[y_far * picture->width * BYTES_PER_PIXEL];
            uint8_t* target = &atlas_2x[((picture->y * 2 + y) * ATLAS_2X_WIDTH + picture->x * 2 + x) * BYTES_PER_PIXEL];

            for (int i = 0; i < BYTES_PER_PIXEL; i++)
            {
                const int sum = 9 * near_line[x_near * BYTES_PER_PIXEL + i] + 3 * near_line[x_far * BYTES_PER_PIXEL + i]
                    + 3 * far_line[x_near * BYTES_PER_PIXEL + i] + far_line[x_far * BYTES_PER_PIXEL + i];
                target[i] = (uint8_t)((sum + 8) / 16);
            }
        }
    }
}

// Each picture has in the 2x atlas twice its coordinates, so it has the same texture coordinates. The fonts are drawn apart
static void draw_pictures_2x(void)
{
    for (int i = 0; i < picture_count; i++)
    {
        const Picture* picture = &pictures[i];
        if (picture->pixels_2x != NULL)
        {
            copy_pixels(atlas_2x, ATLAS_2X_WIDTH, picture->x * 2, picture->y * 2, picture->pixels_2x, picture->width * 2, picture->height * 2);
        }
        else if (!is_font(picture))
        {
            printf("%s has no picture at double size: enlarged\n", picture->name);
            draw_enlarged_picture(picture);
        }
    }
}

static uint8_t* read_file(const char* file_name)
{
    FILE* file = fopen(file_name, "rb");
    if (file == NULL)
    {
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    const long length = ftell(file);
    fseek(file, 0, SEEK_SET);

    uint8_t* buffer = length > 0 ? malloc(length) : NULL;
    if (buffer != NULL && fread(buffer, 1, length, file) != (size_t)length)
    {
        free(buffer);
        buffer = NULL;
    }

    fclose(file);
    return buffer;
}

// The box of a glyph in pixels, from its outline: the one that the font has for some glyphs, as the ellipsis, is wrong
static void get_glyph_box(const stbtt_vertex* vertices, int vertex_count, float scale, int* left, int* top, int* right, int* bottom)
{
    int x_min = INT_MAX;
    int y_min = INT_MAX;
    int x_max = INT_MIN;
    int y_max = INT_MIN;
    for (int i = 0; i < vertex_count; i++)
    {
        const stbtt_vertex* vertex = &vertices[i];
        x_min = min(x_min, vertex->x);
        y_min = min(y_min, vertex->y);
        x_max = max(x_max, vertex->x);
        y_max = max(y_max, vertex->y);

        if (vertex->type == STBTT_vcurve)
        {
            x_min = min(x_min, vertex->cx);
            y_min = min(y_min, vertex->cy);
            x_max = max(x_max, vertex->cx);
            y_max = max(y_max, vertex->cy);
        }
    }

    // The y of the font goes up
    *left = (int)floorf(x_min * scale);
    *top = (int)floorf(-y_max * scale);
    *right = (int)ceilf(x_max * scale);
    *bottom = (int)ceilf(-y_min * scale);
}

// One that the font doesn't have is left out. A glyph has a transparent pixel on each side for the filter of OpenGL
static bool draw_character(const stbtt_fontinfo* info, float size, int c, uint8_t* target_pixels, int target_width, int target_height, int* x, int* y, int* row_height, Glyph* glyph)
{
    const float font_scale = stbtt_ScaleForMappingEmToPixels(info, size);
    const char character = (char)c;
    wchar_t unicode;
    if (MultiByteToWideChar(CODE_PAGE, MB_ERR_INVALID_CHARS, &character, 1, &unicode, 1) != 1)
    {
        return true;
    }

    // Selawik doesn't have the ordinals: they are a small raised letter
    const bool is_ordinal = (unicode == 0xaa || unicode == 0xba) && stbtt_FindGlyphIndex(info, unicode) == 0;
    const float scale = is_ordinal ? font_scale * ORDINAL_SIZE : font_scale;
    const int raise = is_ordinal ? (int)(size * ORDINAL_RAISE + 0.5f) : 0;
    if (is_ordinal)
    {
        unicode = unicode == 0xaa ? 'a' : 'o';
    }

    const int index = stbtt_FindGlyphIndex(info, unicode);
    stbtt_vertex* vertices = NULL;
    const int vertex_count = index != 0 ? stbtt_GetGlyphShape(info, index, &vertices) : 0;
    if (vertex_count == 0)
    {
        return true;
    }

    int left, top, right, bottom;
    get_glyph_box(vertices, vertex_count, scale, &left, &top, &right, &bottom);

    *glyph = (Glyph){ 0, 0, right - left + 2, bottom - top + 2, left - 1, top - 1 - raise };

    if (*x + glyph->width > target_width)
    {
        *x = 0;
        *y += *row_height + PICTURE_GAP;
        *row_height = 0;
    }

    if (*y + glyph->height > target_height)
    {
        printf("The fonts don't fit in the texture\n");
        stbtt_FreeShape(info, vertices);
        return false;
    }

    glyph->x = *x;
    glyph->y = *y;
    *x += glyph->width + PICTURE_GAP;
    *row_height = max(*row_height, glyph->height);

    const int width = right - left;
    const int height = bottom - top;
    uint8_t* bitmap = calloc((size_t)width * height, 1);
    if (bitmap == NULL)
    {
        stbtt_FreeShape(info, vertices);
        printf("Not enough memory\n");
        return false;
    }

    stbtt__bitmap target_bitmap = { width, height, width, bitmap };
    stbtt_Rasterize(&target_bitmap, GLYPH_FLATNESS, vertices, vertex_count, scale, scale, 0.0f, 0.0f, left, top, 1, NULL);
    stbtt_FreeShape(info, vertices);

    // White, also where it's transparent, so the edges aren't darker when it's filtered
    for (int j = 0; j < glyph->height; j++)
    {
        for (int k = 0; k < glyph->width; k++)
        {
            const bool is_inside = j > 0 && j <= height && k > 0 && k <= width;
            uint8_t* target = &target_pixels[((glyph->y + j) * target_width + glyph->x + k) * BYTES_PER_PIXEL];
            memset(target, 0xff, BYTES_PER_PIXEL - 1);
            target[BYTES_PER_PIXEL - 1] = is_inside ? bitmap[(j - 1) * width + k - 1] : 0;
        }
    }

    free(bitmap);
    return true;
}

// Draws a font from a position of a texture, which goes on after it
static bool draw_font(const char* fonts_folder, const Font* font, int scale_factor, uint8_t* target_pixels, int target_width, int target_height, int* x, int* y, int* row_height, Glyph* font_glyphs)
{
    char name[MAX_PATH];
    snprintf(name, sizeof(name), "%s\\%s", fonts_folder, font->file_name);

    uint8_t* data = read_file(name);
    stbtt_fontinfo info;
    if (data == NULL || !stbtt_InitFont(&info, data, 0))
    {
        printf("%s can't be read\n", name);
        free(data);
        return false;
    }

    bool result = true;
    for (int c = ' ' + 1; result && c < CHARACTER_COUNT; c++)
    {
        result = draw_character(&info, font->size * scale_factor, c, target_pixels, target_width, target_height, x, y, row_height, &font_glyphs[c]);
    }

    free(data);
    return result;
}

// Under the pictures: all the fonts at double size, and at 100 % the fixed width one, as the others are pictures
static bool draw_fonts(const char* fonts_folder)
{
    const int pictures_end = rows[row_count - 1].y + rows[row_count - 1].height + PICTURE_GAP;

    int x = 0;
    int y = pictures_end;
    int row_height = 0;
    if (!draw_font(fonts_folder, &fonts[FONT_MONO], 1, atlas, ATLAS_WIDTH, ATLAS_HEIGHT, &x, &y, &row_height, glyphs_mono))
    {
        return false;
    }

    x = 0;
    y = pictures_end * 2;
    row_height = 0;
    for (int i = 0; i < FONT_COUNT; i++)
    {
        if (!draw_font(fonts_folder, &fonts[i], 2, atlas_2x, ATLAS_2X_WIDTH, ATLAS_2X_HEIGHT, &x, &y, &row_height, glyphs[i]))
        {
            return false;
        }
    }

    return true;
}

static bool write_file(const char* file_name, const void* buffer, size_t length)
{
    FILE* file = fopen(file_name, "wb");
    if (file == NULL)
    {
        printf("%s can't be written\n", file_name);
        return false;
    }

    const bool written = fwrite(buffer, 1, length, file) == length;
    const bool closed = fclose(file) == 0;
    if (!written || !closed)
    {
        printf("%s can't be written\n", file_name);
        return false;
    }

    return true;
}

static bool write_texture(const char* file_name, const uint8_t* pixels, int width, int height)
{
    size_t length;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(pixels, width, height, BYTES_PER_PIXEL, &length, PNG_LEVEL, MZ_FALSE);
    if (png == NULL)
    {
        printf("Not enough memory\n");
        return false;
    }

    const bool result = write_file(file_name, png, length);
    mz_free(png);
    return result;
}

static bool write_header(const char* file_name)
{
    static char text[PICTURES_MAX * 512];
    const size_t size = sizeof(text);

    qsort(pictures, picture_count, sizeof(Picture), compare_names);

    int length = snprintf(text, size,
        "// Made by tools/atlas_builder from the pictures of images/atlas: don't edit it by hand\r\n"
        "\r\n"
        "#ifndef TEXTURE_ATLAS_H\r\n"
        "#define TEXTURE_ATLAS_H\r\n"
        "\r\n");

    for (int i = 0; i < picture_count && !pictures[i].is_icon; i++)
    {
        const Picture* picture = &pictures[i];
        length += snprintf(text + length, size - length,
            "#define ATLAS_%s_X %d\r\n"
            "#define ATLAS_%s_Y %d\r\n"
            "#define ATLAS_%s_WIDTH %d\r\n"
            "#define ATLAS_%s_HEIGHT %d\r\n"
            "\r\n",
            picture->name, picture->x, picture->name, picture->y, picture->name, picture->width, picture->name, picture->height);
    }

    length += snprintf(text + length, size - length, "// x, y, width, height\r\n");
    for (int i = 0; i < picture_count; i++)
    {
        const Picture* picture = &pictures[i];
        if (picture->is_icon)
        {
            length += snprintf(text + length, size - length, "#define ATLAS_ICON_%-22s %d, %d, %d, %d\r\n",
                picture->name, picture->x, picture->y, picture->width, picture->height);
        }
    }

    length += snprintf(text + length, size - length, "\r\n#endif\r\n");

    return write_file(file_name, text, (size_t)length);
}

static int write_glyphs(char* text, size_t size, const Glyph* font_glyphs, const char* indent)
{
    int length = 0;
    for (int c = 0; c < CHARACTER_COUNT; c++)
    {
        const Glyph* glyph = &font_glyphs[c];
        if (glyph->width > 0)
        {
            length += snprintf(text + length, size - length, "%s[0x%02x] = { %d, %d, %d, %d, %d, %d },\r\n",
                indent, c, glyph->x, glyph->y, glyph->width, glyph->height, glyph->x_offset, glyph->y_offset);
        }
    }

    return length;
}

static bool write_fonts_header(const char* file_name)
{
    static char text[(FONT_COUNT + 1) * CHARACTER_COUNT * 64 + 1024];
    const size_t size = sizeof(text);

    int length = snprintf(text, size,
        "// Made by tools/atlas_builder from the .ttf files of fonts: don't edit it by hand\r\n"
        "\r\n"
        "#ifndef TEXTURE_FONTS_2X_H\r\n"
        "#define TEXTURE_FONTS_2X_H\r\n"
        "\r\n"
        "#include <stdint.h>\r\n"
        "\r\n"
        "// In pixels of its texture. The offsets are from the position of the text and from the baseline\r\n"
        "typedef struct\r\n"
        "{\r\n"
        "    int16_t x;\r\n"
        "    int16_t y;\r\n"
        "    int16_t width;\r\n"
        "    int16_t height;\r\n"
        "    int16_t x_offset;\r\n"
        "    int16_t y_offset;\r\n"
        "} Texture_Glyph;\r\n"
        "\r\n"
        "// Of texture_2x.png\r\n"
        "static const Texture_Glyph texture_glyphs_2x[%d][%d] =\r\n"
        "{\r\n", FONT_COUNT, CHARACTER_COUNT);

    for (int i = 0; i < FONT_COUNT; i++)
    {
        length += snprintf(text + length, size - length, "    // %s\r\n    {\r\n", fonts[i].picture_name);
        length += write_glyphs(text + length, size - length, glyphs[i], "        ");
        length += snprintf(text + length, size - length, "    }%s\r\n", i + 1 < FONT_COUNT ? "," : "");
    }

    length += snprintf(text + length, size - length,
        "};\r\n"
        "\r\n"
        "// FONT_MONO in texture.png. The other fonts are pictures there\r\n"
        "static const Texture_Glyph texture_glyphs_mono[%d] =\r\n"
        "{\r\n", CHARACTER_COUNT);
    length += write_glyphs(text + length, size - length, glyphs_mono, "    ");
    length += snprintf(text + length, size - length, "};\r\n\r\n#endif\r\n");

    return write_file(file_name, text, (size_t)length);
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        printf("Usage: atlas_builder <resources folder>\n");
        return 1;
    }

    char pictures_folder[MAX_PATH];
    char icons_folder[MAX_PATH];
    char pictures_2x_folder[MAX_PATH];
    char icons_2x_folder[MAX_PATH];
    char texture_name[MAX_PATH];
    char header_name[MAX_PATH];
    char texture_2x_name[MAX_PATH];
    char fonts_header_name[MAX_PATH];
    char fonts_folder[MAX_PATH];
    snprintf(pictures_folder, MAX_PATH, "%s\\images\\atlas", argv[1]);
    snprintf(icons_folder, MAX_PATH, "%s\\images\\atlas\\icons", argv[1]);
    snprintf(pictures_2x_folder, MAX_PATH, "%s\\images\\atlas_2x", argv[1]);
    snprintf(icons_2x_folder, MAX_PATH, "%s\\images\\atlas_2x\\icons", argv[1]);
    snprintf(texture_name, MAX_PATH, "%s\\images\\texture.png", argv[1]);
    snprintf(header_name, MAX_PATH, "%s\\texture_atlas.h", argv[1]);
    snprintf(texture_2x_name, MAX_PATH, "%s\\images\\texture_2x.png", argv[1]);
    snprintf(fonts_header_name, MAX_PATH, "%s\\texture_fonts_2x.h", argv[1]);
    snprintf(fonts_folder, MAX_PATH, "%s\\fonts", argv[1]);

    if (!load_folder(pictures_folder, pictures_2x_folder, false) || !load_folder(icons_folder, icons_2x_folder, true) || !place_pictures())
    {
        return 1;
    }

    draw_pictures();
    draw_pictures_2x();

    if (!draw_fonts(fonts_folder))
    {
        return 1;
    }

    if (!write_texture(texture_name, atlas, ATLAS_WIDTH, ATLAS_HEIGHT) || !write_header(header_name)
        || !write_texture(texture_2x_name, atlas_2x, ATLAS_2X_WIDTH, ATLAS_2X_HEIGHT) || !write_fonts_header(fonts_header_name))
    {
        return 1;
    }

    const Row* last_row = &rows[row_count - 1];
    printf("%d pictures in texture.png, %d of its %d lines used\n", picture_count, last_row->y + last_row->height, ATLAS_HEIGHT);
    return 0;
}
